# MyAndroidApp

这是一个简单的 Android 应用程序示例。

## 项目结构

```
MyAndroidApp/
├── build.gradle              # 项目级构建配置
├── settings.gradle           # 项目设置
├── gradle.properties         # Gradle 属性配置
└── app/
    ├── build.gradle          # 应用级构建配置
    ├── proguard-rules.pro    # ProGuard 混淆规则
    └── src/main/
        ├── AndroidManifest.xml
        ├── java/com/example/myandroidapp/
        │   └── MainActivity.java
        └── res/
            ├── layout/
            │   └── activity_main.xml
            ├── values/
            │   ├── colors.xml
            │   ├── strings.xml
            │   └── themes.xml
            └── mipmap-*/
                └── ic_launcher(.xml)
```

## 功能说明

这个应用是一个简单的计数器应用：
- 显示一个文本视图，初始显示"点击次数：0"
- 显示一个按钮，文本为"点击我"
- 每次点击按钮，计数加 1，并更新文本视图

## 如何构建

### 前提条件
- Android Studio Arctic Fox 或更高版本
- JDK 17 或更高版本
- Android SDK API 34

### 构建步骤

1. **使用 Android Studio**（推荐）
   - 打开 Android Studio
   - 选择 "Open an Existing Project"
   - 选择 `MyAndroidApp` 文件夹
   - 等待 Gradle 同步完成
   - 点击 "Run" 按钮运行应用

2. **使用命令行**
   ```bash
   cd MyAndroidApp
   ./gradlew assembleDebug
   ```
   生成的 APK 文件位于：`app/build/outputs/apk/debug/app-debug.apk`

## 系统要求

- **最低 SDK 版本**: 24 (Android 7.0 Nougat)
- **目标 SDK 版本**: 34 (Android 14)
- **编译 SDK 版本**: 34

## 依赖项

- AndroidX AppCompat: 1.6.1
- Material Components: 1.9.0
- ConstraintLayout: 2.1.4

## 注意事项

由于本环境没有安装完整的 Android SDK 和 Gradle，无法在此直接编译项目。请将此项目导入到 Android Studio 中进行构建和运行。
