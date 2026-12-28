# Walk 模型

`98_01.onnx` 的输入为 `obs [1,720]`，输出为 `actions [1,21]`。示例以 50 Hz 推理。模型路径和参考姿态在 `config/deploy.toml` 的 `[walk]` 中配置，适配代码位于应用的 `src/models/walk.cpp`。
