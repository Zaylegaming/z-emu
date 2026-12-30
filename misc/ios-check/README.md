# Check of the iOS app

`run.sh` starts the app in a simulator, opens small programs, and keeps pictures and logs. The tests
in `ui` press buttons like a person. The iOS workflow runs it after each build. It needs
[XcodeGen](https://github.com/yonaskolb/XcodeGen).

`lenny.3dsx` and `keyboard.3dsx` come from the
[examples of devkitPro](https://github.com/devkitPro/3ds-examples), which are in the public domain
(`graphics/gpu/lenny` and `input/software-keyboard`).
