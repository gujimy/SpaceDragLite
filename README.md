# SpaceDragLite

vr 空间拖拽工具

OVR Advanced Settings 同款空间拖拽功能

OVR Advanced Settings 轻量替代方案

当前只在quest2 测试可用

## 当前功能

- 空间拖拽（左手/右手）
- 双键组合重置（左右重置键同时按下）
- 随 SteamVR 自动启动（桌面 UI 开关）
- 跟随 SteamVR 退出（SteamVR 关闭后本程序自动退出）
- 单实例运行（重复启动会被拦截）
- 一键重置 SteamVR 绑定覆盖为默认值（桌面 UI 按钮）
- 打开 SteamVR 绑定设置

## UI 说明（桌面窗口）

- `随 SteamVR 自动启动`：勾选后立即生效并自动保存
- `打开 SteamVR 绑定设置`：直接打开本应用绑定页
- `重置 SteamVR 绑定为默认值`：清理本应用绑定覆盖，执行后建议重启 SteamVR
- 拖拽引擎行为：程序启动即运行，程序退出即停止（无手动启停按钮）

说明：`安装清单（Manifest）` 按钮已移除。程序启动时会自动安装/更新 manifest。
说明：程序启动时会向 OpenVR 注册 `app_key`（`steam.overlay.spacedraglite`），
用于与 SteamVR 自启动/退出联动。

## 默认绑定（见 action manifest 默认文件）

- 左手拖拽：左摇杆按下
- 右手拖拽：右摇杆按下
- 重置组合键：左手 Y 重置键 + 右手 B 重置键（同时按下）

## 构建

```bat
build_spacedraglite.bat
```

输出：

- `build\Release\SpaceDragLite.exe`
- `build\Release\openvr_api.dll`

发布目录体积（当前）：

- 约 `0.93 MB`（`exe + openvr_api.dll + manifest/bindings`）

## 故障排查

 - 软件存放目录避免使用中文路径

- 自启动看起来未生效：
  - 先在桌面窗口勾选 `随 SteamVR 自动启动`（会自动保存）
  - 完全退出 SteamVR 后重新启动
  - 若仍不生效，确认是否存在多个旧版 SpaceDragLite 目录并混用

- 绑定异常：
  - 点击 `重置 SteamVR 绑定为默认值`
  - 重启 SteamVR 后重新测试

