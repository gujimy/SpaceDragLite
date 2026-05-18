#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <openvr.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{
constexpr const char* kAppKey = "steam.overlay.spacedraglite";
constexpr const char* kAppVersion = "v0.1";
constexpr const char* kSteamLaunchArg = "--steamvr-launch";
constexpr const wchar_t* kMutexName = L"Global\\SpaceDragLite.SingleInstance";
constexpr int kAppIconResourceId = 101;
constexpr UINT_PTR kMainTimerId = 1;
constexpr UINT kMainTimerMs = 16;
constexpr UINT kTrayIconMsg = WM_APP + 1;
constexpr UINT kTrayIconId = 1;
constexpr double kDefaultDragMultiplier = 1.0;
constexpr double kDefaultMaxStepMeters = 0.75;
constexpr int kUiMargin = 14;
constexpr int kUiGap = 8;
constexpr int kUiControlW = 300;
constexpr int kUiCheckH = 24;
constexpr int kUiBtnH = 30;
constexpr int kUiStatusH = 56;

enum ControlId
{
    IdCheckAutoStart = 1001,
    IdBtnOpenBinding = 1002,
    IdBtnResetBindings = 1003,
    IdStatus = 1004
};

struct Config
{
    bool autoStart = false;
    double dragMultiplier = kDefaultDragMultiplier;
    double maxStepMeters = kDefaultMaxStepMeters;
};

std::wstring toWide( const std::string& s )
{
    if ( s.empty() )
    {
        return {};
    }
    const int n = MultiByteToWideChar(
        CP_UTF8, 0, s.c_str(), static_cast<int>( s.size() ), nullptr, 0 );
    if ( n <= 0 )
    {
        return {};
    }
    std::wstring w;
    w.resize( static_cast<size_t>( n ) );
    MultiByteToWideChar(
        CP_UTF8, 0, s.c_str(), static_cast<int>( s.size() ), w.data(), n );
    return w;
}

std::string toUtf8( const std::wstring& w )
{
    if ( w.empty() )
    {
        return {};
    }
    const int n = WideCharToMultiByte( CP_UTF8,
                                       0,
                                       w.c_str(),
                                       static_cast<int>( w.size() ),
                                       nullptr,
                                       0,
                                       nullptr,
                                       nullptr );
    if ( n <= 0 )
    {
        return {};
    }
    std::string s;
    s.resize( static_cast<size_t>( n ) );
    WideCharToMultiByte( CP_UTF8,
                         0,
                         w.c_str(),
                         static_cast<int>( w.size() ),
                         s.data(),
                         n,
                         nullptr,
                         nullptr );
    return s;
}

std::wstring exePath()
{
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW( nullptr, path, MAX_PATH );
    return path;
}

std::wstring exeDir()
{
    std::filesystem::path p( exePath() );
    return p.parent_path().wstring();
}

std::wstring joinPath( const std::wstring& a, const std::wstring& b )
{
    std::filesystem::path p( a );
    p /= b;
    return p.wstring();
}

std::string readTextFileUtf8( const std::wstring& path, bool& ok )
{
    ok = false;
    std::ifstream in( path, std::ios::binary );
    if ( !in )
    {
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    ok = true;
    return ss.str();
}

bool writeTextFileUtf8( const std::wstring& path, const std::string& data )
{
    std::ofstream out( path, std::ios::binary | std::ios::trunc );
    if ( !out )
    {
        return false;
    }
    out.write( data.data(), static_cast<std::streamsize>( data.size() ) );
    return out.good();
}

bool hasCommandLineFlag( const wchar_t* flag )
{
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW( GetCommandLineW(), &argc );
    if ( !argv )
    {
        return false;
    }

    bool found = false;
    for ( int i = 1; i < argc; ++i )
    {
        if ( _wcsicmp( argv[i], flag ) == 0 )
        {
            found = true;
            break;
        }
    }
    LocalFree( argv );
    return found;
}

std::string asciiLower( std::string s )
{
    std::transform( s.begin(), s.end(), s.begin(), []( unsigned char c ) {
        return static_cast<char>( std::tolower( c ) );
    } );
    return s;
}

using Json = nlohmann::ordered_json;

bool getConfigDirFromVrPaths( const std::string& vrpathText, std::wstring& outConfigDir )
{
    Json root;
    try
    {
        root = Json::parse( vrpathText );
    }
    catch ( const Json::exception& )
    {
        return false;
    }

    if ( !root.contains( "config" ) || !root["config"].is_array()
         || root["config"].empty() || !root["config"][0].is_string() )
    {
        return false;
    }

    outConfigDir = toWide( root["config"][0].get<std::string>() );
    return !outConfigDir.empty();
}

void removeSpaceDragKeysRecursively( Json& node )
{
    if ( node.is_object() )
    {
        const std::string appKeyLower = asciiLower( kAppKey );
        for ( auto it = node.begin(); it != node.end(); )
        {
            const std::string keyLower = asciiLower( it.key() );
            bool shouldRemove = keyLower.find( "spacedraglite" ) != std::string::npos;
            if ( !shouldRemove && keyLower == "lastaccessedexternaloverlaykey"
                 && it->is_string() )
            {
                shouldRemove = asciiLower( it->get<std::string>() ) == appKeyLower;
            }

            if ( shouldRemove )
            {
                it = node.erase( it );
            }
            else
            {
                removeSpaceDragKeysRecursively( it.value() );
                ++it;
            }
        }
    }
    else if ( node.is_array() )
    {
        for ( auto& item : node )
        {
            removeSpaceDragKeysRecursively( item );
        }
    }
}

std::wstring iniPath()
{
    return joinPath( exeDir(), L"bindings.ini" );
}

double readIniDouble( const wchar_t* section, const wchar_t* key, double defVal )
{
    wchar_t buf[128] = {};
    const std::wstring defStr = std::to_wstring( defVal );
    GetPrivateProfileStringW(
        section, key, defStr.c_str(), buf, 128, iniPath().c_str() );
    return _wtof( buf );
}

bool readIniBool( const wchar_t* section, const wchar_t* key, bool defVal )
{
    const int v = GetPrivateProfileIntW(
        section, key, defVal ? 1 : 0, iniPath().c_str() );
    return v != 0;
}

void writeIniBool( const wchar_t* section, const wchar_t* key, bool value )
{
    WritePrivateProfileStringW(
        section, key, value ? L"1" : L"0", iniPath().c_str() );
}

void writeIniDouble( const wchar_t* section, const wchar_t* key, double value )
{
    const std::wstring s = std::to_wstring( value );
    WritePrivateProfileStringW( section, key, s.c_str(), iniPath().c_str() );
}

class SteamVrInput
{
public:
    bool init( const std::string& manifestPath, std::wstring& err )
    {
        if ( !vr::VRInput() )
        {
            err = L"VRInput 不可用";
            return false;
        }

        const auto e = vr::VRInput()->SetActionManifestPath( manifestPath.c_str() );
        if ( e != vr::VRInputError_None )
        {
            err = L"设置 Action Manifest 失败";
            return false;
        }

        if ( !getActionSet( "/actions/main", m_actionSet, err ) )
        {
            return false;
        }
        if ( !getAction( "/actions/main/in/LeftHandSpaceDrag", m_leftDrag, err ) )
        {
            return false;
        }
        if ( !getAction( "/actions/main/in/RightHandSpaceDrag", m_rightDrag, err ) )
        {
            return false;
        }
        if ( !getAction( "/actions/main/in/ResetLeft", m_resetLeft, err ) )
        {
            return false;
        }
        if ( !getAction( "/actions/main/in/ResetRight", m_resetRight, err ) )
        {
            return false;
        }
        return true;
    }

    void update()
    {
        if ( m_actionSet == vr::k_ulInvalidActionSetHandle || !vr::VRInput() )
        {
            return;
        }

        vr::VRActiveActionSet_t set {};
        set.ulActionSet = m_actionSet;
        set.ulRestrictedToDevice = vr::k_ulInvalidInputValueHandle;
        set.nPriority = 0;
        vr::VRInput()->UpdateActionState(
            &set, sizeof( vr::VRActiveActionSet_t ), 1 );
    }

    bool leftDrag() const { return digitalState( m_leftDrag ); }
    bool rightDrag() const { return digitalState( m_rightDrag ); }

    bool resetCombo() const
    {
        vr::InputDigitalActionData_t left {};
        vr::InputDigitalActionData_t right {};
        if ( !getDigitalData( m_resetLeft, left )
             || !getDigitalData( m_resetRight, right ) )
        {
            return false;
        }
        if ( !left.bActive || !left.bState || !right.bActive || !right.bState )
        {
            return false;
        }
        if ( left.activeOrigin == vr::k_ulInvalidInputValueHandle
             || right.activeOrigin == vr::k_ulInvalidInputValueHandle )
        {
            return false;
        }
        return left.activeOrigin != right.activeOrigin;
    }

    bool openBindingUi( std::wstring& err ) const
    {
        if ( !vr::VRInput() )
        {
            err = L"VRInput 不可用";
            return false;
        }
        const auto e = vr::VRInput()->OpenBindingUI(
            kAppKey, m_actionSet, vr::k_ulInvalidInputValueHandle, true );
        if ( e != vr::VRInputError_None )
        {
            err = L"打开绑定界面失败";
            return false;
        }
        return true;
    }

private:
    static bool getActionSet( const char* name,
                              vr::VRActionSetHandle_t& out,
                              std::wstring& err )
    {
        const auto e = vr::VRInput()->GetActionSetHandle( name, &out );
        if ( e != vr::VRInputError_None )
        {
            err = L"获取 ActionSet 失败";
            return false;
        }
        return true;
    }

    static bool getAction( const char* name,
                           vr::VRActionHandle_t& out,
                           std::wstring& err )
    {
        const auto e = vr::VRInput()->GetActionHandle( name, &out );
        if ( e != vr::VRInputError_None )
        {
            err = L"获取 Action 失败";
            return false;
        }
        return true;
    }

    static bool getDigitalData( vr::VRActionHandle_t h,
                                vr::InputDigitalActionData_t& out )
    {
        if ( h == vr::k_ulInvalidActionHandle || !vr::VRInput() )
        {
            return false;
        }
        const auto e = vr::VRInput()->GetDigitalActionData(
            h, &out, sizeof( out ), vr::k_ulInvalidInputValueHandle );
        return e == vr::VRInputError_None;
    }

    static bool digitalState( vr::VRActionHandle_t h )
    {
        vr::InputDigitalActionData_t d {};
        if ( !getDigitalData( h, d ) )
        {
            return false;
        }
        return d.bActive && d.bState;
    }

    vr::VRActionSetHandle_t m_actionSet = vr::k_ulInvalidActionSetHandle;
    vr::VRActionHandle_t m_leftDrag = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t m_rightDrag = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t m_resetLeft = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t m_resetRight = vr::k_ulInvalidActionHandle;
};

class SpaceDragEngine
{
public:
    void init( const Config& cfg )
    {
        m_cfg = cfg;
        m_initialized = true;
        m_hasBasePose = false;
        m_resetLatch = false;
        m_resetJustFired = false;
        m_offset = { 0.0, 0.0, 0.0 };
        m_oldOffset = { 0.0, 0.0, 0.0 };
        m_lastPos = { 0.0, 0.0, 0.0 };
        m_activeHand = vr::TrackedControllerRole_Invalid;
    }

    void updateConfig( const Config& cfg ) { m_cfg = cfg; }
    void setRunning( bool v ) { m_running = v; }
    bool running() const { return m_running; }
    bool hasBasePose() const { return m_hasBasePose; }

    bool primeBasePose( std::wstring& err )
    {
        return syncBaseFromRuntime( err );
    }

    void tick( const SteamVrInput& input )
    {
        if ( !m_initialized || !m_running || !vr::VRSystem()
             || !vr::VRChaperoneSetup() )
        {
            return;
        }

        if ( !m_hasBasePose )
        {
            std::wstring ignoredErr;
            if ( !syncBaseFromRuntime( ignoredErr ) )
            {
                return;
            }
        }

        const bool leftDrag = input.leftDrag();
        const bool rightDrag = input.rightDrag();

        const bool resetNow = input.resetCombo();
        if ( resetNow && !m_resetLatch )
        {
            m_offset = { 0.0, 0.0, 0.0 };
            m_activeHand = vr::TrackedControllerRole_Invalid;
            m_resetJustFired = true;
            if ( m_hasBasePose )
            {
                m_baseStanding = m_originPose;
            }
        }
        m_resetLatch = resetNow;

        vr::ETrackedControllerRole req = vr::TrackedControllerRole_Invalid;
        if ( !m_resetJustFired )
        {
            if ( m_activeHand == vr::TrackedControllerRole_LeftHand && leftDrag )
            {
                req = vr::TrackedControllerRole_LeftHand;
            }
            else if ( m_activeHand == vr::TrackedControllerRole_RightHand && rightDrag )
            {
                req = vr::TrackedControllerRole_RightHand;
            }
            else if ( rightDrag )
            {
                req = vr::TrackedControllerRole_RightHand;
            }
            else if ( leftDrag )
            {
                req = vr::TrackedControllerRole_LeftHand;
            }
        }

        vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount] {};
        vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(
            vr::TrackingUniverseStanding, 0.0f, poses, vr::k_unMaxTrackedDeviceCount );

        if ( req != vr::TrackedControllerRole_Invalid )
        {
            const auto id
                = vr::VRSystem()->GetTrackedDeviceIndexForControllerRole( req );
            const bool valid = id < vr::k_unMaxTrackedDeviceCount
                               && poses[id].bPoseIsValid
                               && poses[id].bDeviceIsConnected
                               && poses[id].eTrackingResult
                                      == vr::TrackingResult_Running_OK;
            if ( valid )
            {
                const auto& m = poses[id].mDeviceToAbsoluteTracking;
                const std::array<double, 3> cur = {
                    static_cast<double>( m.m[0][3] ) + m_offset[0],
                    static_cast<double>( m.m[1][3] ) + m_offset[1],
                    static_cast<double>( m.m[2][3] ) + m_offset[2]
                };

                if ( req == m_activeHand )
                {
                    const std::array<double, 3> d = {
                        ( cur[0] - m_lastPos[0] ) * m_cfg.dragMultiplier,
                        ( cur[1] - m_lastPos[1] ) * m_cfg.dragMultiplier,
                        ( cur[2] - m_lastPos[2] ) * m_cfg.dragMultiplier
                    };
                    if ( std::abs( d[0] ) <= m_cfg.maxStepMeters
                         && std::abs( d[1] ) <= m_cfg.maxStepMeters
                         && std::abs( d[2] ) <= m_cfg.maxStepMeters )
                    {
                        m_offset[0] += d[0];
                        m_offset[1] += d[1];
                        m_offset[2] += d[2];
                    }
                }
                m_lastPos = cur;
                m_activeHand = req;
            }
        }
        else
        {
            m_activeHand = vr::TrackedControllerRole_Invalid;
        }

        if ( m_offset[0] != m_oldOffset[0] || m_offset[1] != m_oldOffset[1]
             || m_offset[2] != m_oldOffset[2] )
        {
            vr::HmdMatrix34_t out = buildOutputPose();
            vr::VRChaperoneSetup()->SetWorkingStandingZeroPoseToRawTrackingPose(
                &out );
            vr::VRChaperoneSetup()->ShowWorkingSetPreview();
            m_oldOffset = m_offset;
        }
        m_resetJustFired = false;
    }

private:
    static std::array<double, 3> transformOffset(
        const vr::HmdMatrix34_t& pose,
        const std::array<double, 3>& offset )
    {
        return {
            pose.m[0][0] * offset[0] + pose.m[0][1] * offset[1]
                + pose.m[0][2] * offset[2],
            pose.m[1][0] * offset[0] + pose.m[1][1] * offset[1]
                + pose.m[1][2] * offset[2],
            pose.m[2][0] * offset[0] + pose.m[2][1] * offset[1]
                + pose.m[2][2] * offset[2]
        };
    }

    bool syncBaseFromRuntime( std::wstring& err )
    {
        if ( !vr::VRChaperoneSetup() )
        {
            err = L"VRChaperoneSetup 不可用";
            m_hasBasePose = false;
            m_activeHand = vr::TrackedControllerRole_Invalid;
            return false;
        }

        vr::HmdMatrix34_t current {};
        if ( !vr::VRChaperoneSetup()->GetWorkingStandingZeroPoseToRawTrackingPose(
                 &current ) )
        {
            err = L"读取 Standing Pose 失败";
            m_hasBasePose = false;
            m_activeHand = vr::TrackedControllerRole_Invalid;
            return false;
        }

        if ( !m_hasBasePose )
        {
            m_originPose = current;
        }

        m_baseStanding = current;
        const auto appliedOffset = transformOffset( current, m_offset );
        m_baseStanding.m[0][3]
            = current.m[0][3] - static_cast<float>( appliedOffset[0] );
        m_baseStanding.m[1][3]
            = current.m[1][3] - static_cast<float>( appliedOffset[1] );
        m_baseStanding.m[2][3]
            = current.m[2][3] - static_cast<float>( appliedOffset[2] );
        m_hasBasePose = true;
        return true;
    }

    vr::HmdMatrix34_t buildOutputPose() const
    {
        vr::HmdMatrix34_t out = m_baseStanding;
        const auto translatedOffset = transformOffset( m_baseStanding, m_offset );
        out.m[0][3]
            = m_baseStanding.m[0][3] + static_cast<float>( translatedOffset[0] );
        out.m[1][3]
            = m_baseStanding.m[1][3] + static_cast<float>( translatedOffset[1] );
        out.m[2][3]
            = m_baseStanding.m[2][3] + static_cast<float>( translatedOffset[2] );
        return out;
    }

    bool m_initialized = false;
    bool m_hasBasePose = false;
    bool m_running = true;
    bool m_resetLatch = false;
    bool m_resetJustFired = false;
    Config m_cfg {};
    vr::HmdMatrix34_t m_baseStanding {};
    vr::HmdMatrix34_t m_originPose {};
    std::array<double, 3> m_offset { 0.0, 0.0, 0.0 };
    std::array<double, 3> m_oldOffset { 0.0, 0.0, 0.0 };
    std::array<double, 3> m_lastPos { 0.0, 0.0, 0.0 };
    vr::ETrackedControllerRole m_activeHand = vr::TrackedControllerRole_Invalid;
};

class MainApp
{
public:
    bool init( HINSTANCE hInst )
    {
        m_hInst = hInst;
        loadConfig();
        m_startMinimized
            = m_cfg.autoStart && hasCommandLineFlag( L"--steamvr-launch" );
        if ( !registerClass() )
        {
            return false;
        }
        if ( !createWindow() )
        {
            return false;
        }
        initOpenVr();
        SetTimer( m_hwnd, kMainTimerId, kMainTimerMs, nullptr );
        return true;
    }

    int run()
    {
        MSG msg {};
        while ( GetMessageW( &msg, nullptr, 0, 0 ) > 0 )
        {
            TranslateMessage( &msg );
            DispatchMessageW( &msg );
        }
        return static_cast<int>( msg.wParam );
    }

private:
    static LRESULT CALLBACK wndProc( HWND hwnd,
                                     UINT msg,
                                     WPARAM wParam,
                                     LPARAM lParam )
    {
        MainApp* app = reinterpret_cast<MainApp*>(
            GetWindowLongPtrW( hwnd, GWLP_USERDATA ) );
        if ( msg == WM_NCCREATE )
        {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>( lParam );
            app = reinterpret_cast<MainApp*>( cs->lpCreateParams );
            SetWindowLongPtrW(
                hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>( app ) );
            app->m_hwnd = hwnd;
        }
        if ( !app )
        {
            return DefWindowProcW( hwnd, msg, wParam, lParam );
        }
        return app->handleMessage( msg, wParam, lParam );
    }

    LRESULT handleMessage( UINT msg, WPARAM wParam, LPARAM lParam )
    {
        switch ( msg )
        {
        case WM_SIZE:
            if ( wParam == SIZE_MINIMIZED )
            {
                hideToTray();
                return 0;
            }
            break;
        case kTrayIconMsg:
            if ( lParam == WM_LBUTTONUP || lParam == WM_LBUTTONDBLCLK )
            {
                restoreFromTray();
            }
            else if ( lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU )
            {
                showTrayMenu();
            }
            return 0;
        case WM_COMMAND:
            if ( lParam == 0 )
            {
                switch ( LOWORD( wParam ) )
                {
                case 1:
                    restoreFromTray();
                    return 0;
                case 2:
                    DestroyWindow( m_hwnd );
                    return 0;
                default:
                    break;
                }
            }
            onCommand( LOWORD( wParam ) );
            return 0;
        case WM_TIMER:
            onTick();
            return 0;
        case WM_DESTROY:
            removeTrayIcon();
            cleanup();
            PostQuitMessage( 0 );
            return 0;
        default:
            return DefWindowProcW( m_hwnd, msg, wParam, lParam );
        }
    }

    bool registerClass()
    {
        WNDCLASSEXW wc {};
        wc.cbSize = sizeof( wc );
        wc.lpfnWndProc = &MainApp::wndProc;
        wc.hInstance = m_hInst;
        wc.lpszClassName = L"SpaceDragLiteMainWindow";
        wc.hCursor = LoadCursor( nullptr, IDC_ARROW );
        wc.hbrBackground = reinterpret_cast<HBRUSH>( COLOR_WINDOW + 1 );
        wc.hIcon = static_cast<HICON>( LoadImageW( m_hInst,
                                                   MAKEINTRESOURCEW(
                                                       kAppIconResourceId ),
                                                   IMAGE_ICON,
                                                   32,
                                                   32,
                                                   LR_DEFAULTCOLOR ) );
        wc.hIconSm = static_cast<HICON>( LoadImageW( m_hInst,
                                                     MAKEINTRESOURCEW(
                                                         kAppIconResourceId ),
                                                     IMAGE_ICON,
                                                     16,
                                                     16,
                                                     LR_DEFAULTCOLOR ) );
        return RegisterClassExW( &wc ) != 0;
    }

    bool createWindow()
    {
        const int clientW = kUiMargin * 2 + kUiControlW;
        const int clientH = kUiMargin + kUiCheckH + kUiGap + kUiBtnH + kUiGap
                            + kUiBtnH + kUiGap + kUiStatusH + kUiMargin;
        RECT rc = { 0, 0, clientW, clientH };
        AdjustWindowRectEx( &rc,
                            WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX
                                & ~WS_THICKFRAME,
                            FALSE,
                            0 );

        m_hwnd = CreateWindowExW( 0,
                                   L"SpaceDragLiteMainWindow",
                                   L"SpaceDragLite v0.1",
                                  WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX
                                      & ~WS_THICKFRAME,
                                  CW_USEDEFAULT,
                                  CW_USEDEFAULT,
                                  rc.right - rc.left,
                                  rc.bottom - rc.top,
                                  nullptr,
                                  nullptr,
                                  m_hInst,
                                  this );
        if ( !m_hwnd )
        {
            return false;
        }

        if ( !addTrayIcon() )
        {
            return false;
        }

        CreateWindowExW( 0,
                         L"BUTTON",
                         L"随 SteamVR 自动启动",
                         WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                         kUiMargin,
                         kUiMargin,
                         kUiControlW,
                         kUiCheckH,
                         m_hwnd,
                         reinterpret_cast<HMENU>(
                             static_cast<INT_PTR>( IdCheckAutoStart ) ),
                         m_hInst,
                         nullptr );
        SendDlgItemMessageW( m_hwnd,
                             IdCheckAutoStart,
                             BM_SETCHECK,
                             m_cfg.autoStart ? BST_CHECKED : BST_UNCHECKED,
                             0 );

        const int yBtn1 = kUiMargin + kUiCheckH + kUiGap;
        const int yBtn2 = yBtn1 + kUiBtnH + kUiGap;
        const int yStatus = yBtn2 + kUiBtnH + kUiGap;
        createButton( IdBtnOpenBinding, L"打开 SteamVR 绑定设置", kUiMargin, yBtn1 );
        createButton(
            IdBtnResetBindings, L"重置 SteamVR 绑定为默认值", kUiMargin, yBtn2 );

        m_hStatus = CreateWindowExW( WS_EX_CLIENTEDGE,
                                     L"STATIC",
                                     L"状态：初始化中",
                                     WS_CHILD | WS_VISIBLE | SS_LEFT,
                                     kUiMargin,
                                     yStatus,
                                     kUiControlW,
                                     kUiStatusH,
                                     m_hwnd,
                                     reinterpret_cast<HMENU>(
                                         static_cast<INT_PTR>( IdStatus ) ),
                                     m_hInst,
                                     nullptr );

        ShowWindow( m_hwnd, m_startMinimized ? SW_SHOWMINIMIZED : SW_SHOW );
        if ( m_startMinimized )
        {
            hideToTray();
        }
        UpdateWindow( m_hwnd );
        return true;
    }

    bool addTrayIcon()
    {
        ZeroMemory( &m_nid, sizeof( m_nid ) );
        m_nid.cbSize = sizeof( m_nid );
        m_nid.hWnd = m_hwnd;
        m_nid.uID = kTrayIconId;
        m_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        m_nid.uCallbackMessage = kTrayIconMsg;
        m_nid.hIcon = static_cast<HICON>( LoadImageW( m_hInst,
                                                      MAKEINTRESOURCEW(
                                                          kAppIconResourceId ),
                                                      IMAGE_ICON,
                                                      16,
                                                      16,
                                                      LR_DEFAULTCOLOR ) );
        if ( !m_nid.hIcon )
        {
            m_nid.hIcon = LoadIconW( nullptr, IDI_APPLICATION );
        }
        lstrcpynW( m_nid.szTip, L"SpaceDragLite v0.1", ARRAYSIZE( m_nid.szTip ) );
        m_trayIconAdded = Shell_NotifyIconW( NIM_ADD, &m_nid ) != FALSE;
        return m_trayIconAdded;
    }

    void removeTrayIcon()
    {
        if ( m_trayIconAdded )
        {
            Shell_NotifyIconW( NIM_DELETE, &m_nid );
            m_trayIconAdded = false;
        }
    }

    void hideToTray()
    {
        ShowWindow( m_hwnd, SW_HIDE );
    }

    void restoreFromTray()
    {
        ShowWindow( m_hwnd, SW_RESTORE );
        SetForegroundWindow( m_hwnd );
    }

    void showTrayMenu()
    {
        HMENU menu = CreatePopupMenu();
        if ( !menu )
        {
            return;
        }
        AppendMenuW( menu, MF_STRING, 1, L"显示主窗口" );
        AppendMenuW( menu, MF_SEPARATOR, 0, nullptr );
        AppendMenuW( menu, MF_STRING, 2, L"退出" );

        POINT pt {};
        GetCursorPos( &pt );
        SetForegroundWindow( m_hwnd );
        TrackPopupMenu(
            menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, m_hwnd, nullptr );
        DestroyMenu( menu );
    }

    void createButton( int id, const wchar_t* text, int x, int y )
    {
        CreateWindowExW( 0,
                         L"BUTTON",
                         text,
                         WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                         x,
                         y,
                         kUiControlW,
                         kUiBtnH,
                         m_hwnd,
                         reinterpret_cast<HMENU>( static_cast<INT_PTR>( id ) ),
                         m_hInst,
                         nullptr );
    }

    void setStatus( const std::wstring& s )
    {
        m_status = s;
        if ( m_hStatus )
        {
            SetWindowTextW( m_hStatus, m_status.c_str() );
        }
    }

    void setAutoStartCheckbox( bool checked )
    {
        SendDlgItemMessageW( m_hwnd,
                             IdCheckAutoStart,
                             BM_SETCHECK,
                             checked ? BST_CHECKED : BST_UNCHECKED,
                             0 );
    }

    void refreshRuntimeStatus()
    {
        if ( !m_persistentStartupWarning.empty() )
        {
            setStatus( L"状态：运行中（部分初始化失败） "
                       + m_persistentStartupWarning );
        }
        else if ( m_waitingForBasePose )
        {
            setStatus( L"状态：等待 Standing Pose 就绪" );
        }
        else
        {
            setStatus( L"状态：运行中" );
        }
    }

    void loadConfig()
    {
        m_cfg.autoStart = readIniBool( L"app", L"autostart", false );
        m_cfg.dragMultiplier
            = readIniDouble( L"runtime", L"drag_multiplier", kDefaultDragMultiplier );
        m_cfg.maxStepMeters
            = readIniDouble( L"runtime", L"max_step_meters", kDefaultMaxStepMeters );
    }

    void saveConfig()
    {
        writeIniBool( L"app", L"autostart", m_cfg.autoStart );
        writeIniDouble( L"runtime", L"drag_multiplier", m_cfg.dragMultiplier );
        writeIniDouble( L"runtime", L"max_step_meters", m_cfg.maxStepMeters );
    }

    std::wstring manifestPath() const
    {
        return joinPath( exeDir(), L"manifest.vrmanifest" );
    }

    std::wstring runtimeManifestPath() const
    {
        return joinPath( exeDir(), L"manifest.runtime.vrmanifest" );
    }

    std::wstring actionManifestPath() const
    {
        return joinPath( exeDir(), L"action_manifest.json" );
    }

    bool writeRuntimeManifest( std::wstring& err )
    {
        std::wstring nativeExe = exePath();
        std::string exeUtf8 = toUtf8( nativeExe );
        for ( auto& c : exeUtf8 )
        {
            if ( c == '\\' )
            {
                c = '/';
            }
        }

        std::ostringstream os;
        os << "{\n"
              "  \"source\": \"builtin\",\n"
              "  \"applications\": [\n"
              "    {\n"
              "      \"app_key\": \""
           << kAppKey
            << "\",\n"
               "      \"launch_type\": \"binary\",\n"
               "      \"binary_path_windows\": \""
            << exeUtf8
            << "\",\n"
               "      \"arguments\": \""
            << kSteamLaunchArg
            << "\",\n"
               "      \"is_dashboard_overlay\": true,\n"
              "      \"strings\": {\n"
              "        \"en_us\": {\n"
              "          \"name\": \"Space Drag Lite\",\n"
              "          \"description\": \"Space drag utility\"\n"
              "        },\n"
              "        \"zh_cn\": {\n"
              "          \"name\": \"Space Drag Lite\",\n"
              "          \"description\": \"空间拖拽工具\"\n"
              "        }\n"
              "      }\n"
              "    }\n"
              "  ]\n"
              "}\n";

        if ( !writeTextFileUtf8( runtimeManifestPath(), os.str() ) )
        {
            err = L"写入运行时 Manifest 失败";
            return false;
        }
        return true;
    }

    bool removeInstalledManifestByAppKey( const char* appKey, std::wstring& err )
    {
        if ( !vr::VRApplications() )
        {
            err = L"OpenVR Applications API 不可用";
            return false;
        }
        if ( !vr::VRApplications()->IsApplicationInstalled( appKey ) )
        {
            return true;
        }

        constexpr uint32_t kSize = 1024;
        char workingDir[kSize] = {};
        vr::EVRApplicationError appErr = vr::VRApplicationError_None;
        vr::VRApplications()->GetApplicationPropertyString(
            appKey,
            vr::VRApplicationProperty_WorkingDirectory_String,
            workingDir,
            kSize,
            &appErr );
        if ( appErr != vr::VRApplicationError_None )
        {
            err = L"读取已安装应用工作目录失败";
            return false;
        }

        const std::filesystem::path dir = toWide( std::string( workingDir ) );
        const auto oldManifest = ( dir / "manifest.vrmanifest" ).string();
        const auto oldRuntime = ( dir / "manifest.runtime.vrmanifest" ).string();
        vr::VRApplications()->RemoveApplicationManifest( oldManifest.c_str() );
        vr::VRApplications()->RemoveApplicationManifest( oldRuntime.c_str() );
        return true;
    }

    bool installManifest( std::wstring& err )
    {
        if ( !m_vrReady || !vr::VRApplications() )
        {
            err = L"OpenVR Applications API 不可用";
            return false;
        }
        if ( !writeRuntimeManifest( err ) )
        {
            return false;
        }
        if ( !removeInstalledManifestByAppKey( kAppKey, err ) )
        {
            return false;
        }

        vr::VRApplications()->RemoveApplicationManifest(
            toUtf8( manifestPath() ).c_str() );
        vr::VRApplications()->RemoveApplicationManifest(
            toUtf8( runtimeManifestPath() ).c_str() );

        const auto e = vr::VRApplications()->AddApplicationManifest(
            toUtf8( runtimeManifestPath() ).c_str(), false );
        if ( e != vr::VRApplicationError_None )
        {
            err = L"安装 Manifest 失败";
            return false;
        }
        return true;
    }

    bool setAutoStart( bool enabled, std::wstring& err )
    {
        if ( !m_vrReady || !vr::VRApplications() )
        {
            err = L"OpenVR Applications API 不可用";
            return false;
        }
        const auto e = vr::VRApplications()->SetApplicationAutoLaunch(
            kAppKey, enabled );
        if ( e != vr::VRApplicationError_None )
        {
            err = L"设置自启动失败";
            return false;
        }
        return true;
    }

    bool resetBindingsToDefault( std::wstring& err )
    {
        wchar_t localAppData[MAX_PATH] = {};
        if ( GetEnvironmentVariableW( L"LOCALAPPDATA", localAppData, MAX_PATH )
             == 0 )
        {
            err = L"读取 LOCALAPPDATA 失败";
            return false;
        }

        const std::wstring vrpaths = joinPath(
            joinPath( localAppData, L"openvr" ), L"openvrpaths.vrpath" );
        bool ok = false;
        const std::string vrpathText = readTextFileUtf8( vrpaths, ok );
        if ( !ok )
        {
            err = L"读取 openvrpaths.vrpath 失败";
            return false;
        }

        std::wstring configDir;
        if ( !getConfigDirFromVrPaths( vrpathText, configDir ) )
        {
            err = L"解析 openvrpaths.vrpath 失败";
            return false;
        }
        const std::wstring settingsPath = joinPath( configDir, L"steamvr.vrsettings" );

        std::string settings = readTextFileUtf8( settingsPath, ok );
        if ( !ok )
        {
            err = L"读取 steamvr.vrsettings 失败";
            return false;
        }

        Json settingsRoot;
        try
        {
            settingsRoot = Json::parse( settings );
        }
        catch ( const Json::exception& )
        {
            err = L"解析 steamvr.vrsettings 失败";
            return false;
        }
        removeSpaceDragKeysRecursively( settingsRoot );
        settings = settingsRoot.dump( 2 );
        settings.push_back( '\n' );

        if ( !writeTextFileUtf8( settingsPath, settings ) )
        {
            err = L"写回 steamvr.vrsettings 失败";
            return false;
        }

        const std::wstring inputDir = joinPath( configDir, L"input" );
        WIN32_FIND_DATAW fd {};
        const std::wstring pattern = joinPath( inputDir, L"*spacedraglite*" );
        HANDLE hFind = FindFirstFileW( pattern.c_str(), &fd );
        std::vector<std::wstring> failedFiles;
        if ( hFind != INVALID_HANDLE_VALUE )
        {
            do
            {
                if ( ( fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) == 0 )
                {
                    const std::wstring f = joinPath( inputDir, fd.cFileName );
                    if ( !DeleteFileW( f.c_str() ) )
                    {
                        failedFiles.push_back( fd.cFileName );
                    }
                }
            } while ( FindNextFileW( hFind, &fd ) );
            const DWORD findErr = GetLastError();
            FindClose( hFind );
            if ( findErr != ERROR_NO_MORE_FILES )
            {
                err = L"遍历 input 绑定目录失败";
                return false;
            }
        }
        else
        {
            const DWORD findErr = GetLastError();
            if ( findErr != ERROR_FILE_NOT_FOUND && findErr != ERROR_PATH_NOT_FOUND )
            {
                err = L"读取 input 绑定目录失败";
                return false;
            }
        }

        if ( !failedFiles.empty() )
        {
            err = L"删除绑定覆盖文件失败：";
            for ( size_t i = 0; i < failedFiles.size(); ++i )
            {
                if ( i > 0 )
                {
                    err += L"，";
                }
                err += failedFiles[i];
                if ( i >= 2 && failedFiles.size() > 3 )
                {
                    err += L" 等";
                    break;
                }
            }
            return false;
        }
        return true;
    }

    void initOpenVr()
    {
        vr::EVRInitError e = vr::VRInitError_None;
        vr::VR_Init( &e, vr::VRApplication_Background );
        if ( e != vr::VRInitError_None )
        {
            setStatus( L"状态：VR 初始化失败" );
            return;
        }
        m_vrReady = true;

        if ( vr::VRApplications() )
        {
            vr::VRApplications()->IdentifyApplication( GetCurrentProcessId(), kAppKey );
        }

        std::wstring inErr;
        if ( !m_input.init( toUtf8( actionManifestPath() ), inErr ) )
        {
            setStatus( L"状态：" + inErr );
            return;
        }

        m_persistentStartupWarning.clear();
        m_waitingForBasePose = false;
        std::vector<std::wstring> startupWarnings;
        std::wstring mErr;
        if ( !installManifest( mErr ) )
        {
            startupWarnings.push_back( L"Manifest 安装失败：" + mErr );
        }
        std::wstring aErr;
        if ( !setAutoStart( m_cfg.autoStart, aErr ) )
        {
            startupWarnings.push_back( L"自启动设置失败：" + aErr );
        }

        if ( !startupWarnings.empty() )
        {
            m_persistentStartupWarning = startupWarnings.front();
        }

        m_engine.init( m_cfg );
        m_engine.setRunning( true );
        std::wstring baseErr;
        if ( !m_engine.primeBasePose( baseErr ) )
        {
            m_waitingForBasePose = true;
        }
        refreshRuntimeStatus();
    }

    bool processVrLifecycleEvents()
    {
        if ( !m_vrReady )
        {
            return false;
        }
        if ( !vr::VRSystem() )
        {
            DestroyWindow( m_hwnd );
            return true;
        }
        vr::VREvent_t ev {};
        while ( vr::VRSystem()->PollNextEvent( &ev, sizeof( ev ) ) )
        {
            if ( ev.eventType == vr::VREvent_Quit )
            {
                vr::VRSystem()->AcknowledgeQuit_Exiting();
                DestroyWindow( m_hwnd );
                return true;
            }
        }
        return false;
    }

    void onTick()
    {
        if ( !m_vrReady )
        {
            return;
        }
        if ( processVrLifecycleEvents() )
        {
            return;
        }
        const bool hadBasePose = m_engine.hasBasePose();
        m_input.update();
        m_engine.tick( m_input );
        if ( m_waitingForBasePose && !hadBasePose && m_engine.hasBasePose() )
        {
            m_waitingForBasePose = false;
            refreshRuntimeStatus();
        }
    }

    void onCommand( int id )
    {
        switch ( id )
        {
        case IdBtnOpenBinding:
        {
            std::wstring err;
            if ( !m_input.openBindingUi( err ) )
            {
                MessageBoxW(
                    m_hwnd, err.c_str(), L"打开绑定界面失败", MB_OK | MB_ICONWARNING );
            }
            break;
        }
        case IdCheckAutoStart:
        {
            const auto checked
                = SendDlgItemMessageW( m_hwnd, IdCheckAutoStart, BM_GETCHECK, 0, 0 );
            const bool requestedAutoStart = ( checked == BST_CHECKED );
            const bool previousAutoStart = m_cfg.autoStart;

            std::wstring e1;
            if ( !installManifest( e1 ) )
            {
                setAutoStartCheckbox( previousAutoStart );
                MessageBoxW( m_hwnd,
                             e1.c_str(),
                             L"清单错误",
                             MB_OK | MB_ICONWARNING );
                return;
            }
            std::wstring e2;
            if ( !setAutoStart( requestedAutoStart, e2 ) )
            {
                setAutoStartCheckbox( previousAutoStart );
                MessageBoxW( m_hwnd,
                             e2.c_str(),
                             L"自启动错误",
                             MB_OK | MB_ICONWARNING );
                return;
            }
            m_cfg.autoStart = requestedAutoStart;
            m_persistentStartupWarning.clear();
            saveConfig();
            setStatus( L"状态：自启动设置已自动保存" );
            break;
        }
        case IdBtnResetBindings:
        {
            std::wstring err;
            if ( !resetBindingsToDefault( err ) )
            {
                MessageBoxW(
                    m_hwnd, err.c_str(), L"重置绑定失败", MB_OK | MB_ICONWARNING );
            }
            else
            {
                MessageBoxW( m_hwnd,
                             L"已清理 SpaceDragLite 绑定覆盖，请重启 SteamVR。",
                             L"重置完成",
                             MB_OK | MB_ICONINFORMATION );
            }
            break;
        }
        default:
            break;
        }
    }

    void cleanup()
    {
        if ( m_hwnd )
        {
            KillTimer( m_hwnd, kMainTimerId );
        }
        if ( m_vrReady )
        {
            vr::VR_Shutdown();
            m_vrReady = false;
        }
    }

    HINSTANCE m_hInst = nullptr;
    HWND m_hwnd = nullptr;
    HWND m_hStatus = nullptr;
    NOTIFYICONDATAW m_nid {};
    bool m_trayIconAdded = false;
    bool m_vrReady = false;
    bool m_startMinimized = false;
    bool m_waitingForBasePose = false;
    Config m_cfg {};
    std::wstring m_status;
    std::wstring m_persistentStartupWarning;
    SteamVrInput m_input;
    SpaceDragEngine m_engine;
};

} // namespace

int WINAPI wWinMain( HINSTANCE hInstance, HINSTANCE, PWSTR, int )
{
    HANDLE mutex = CreateMutexW( nullptr, FALSE, kMutexName );
    if ( !mutex )
    {
        MessageBoxW( nullptr, L"创建互斥锁失败。", L"SpaceDragLite", MB_OK | MB_ICONERROR );
        return 1;
    }
    if ( GetLastError() == ERROR_ALREADY_EXISTS )
    {
        MessageBoxW( nullptr,
                     L"SpaceDragLite 已在运行，已阻止重复启动。",
                     L"SpaceDragLite",
                     MB_OK | MB_ICONINFORMATION );
        CloseHandle( mutex );
        return 0;
    }

    INITCOMMONCONTROLSEX icc {};
    icc.dwSize = sizeof( icc );
    icc.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx( &icc );

    MainApp app;
    if ( !app.init( hInstance ) )
    {
        MessageBoxW( nullptr, L"窗口初始化失败。", L"SpaceDragLite", MB_OK | MB_ICONERROR );
        CloseHandle( mutex );
        return 1;
    }

    const int rc = app.run();
    CloseHandle( mutex );
    return rc;
}
