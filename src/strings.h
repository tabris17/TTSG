// TTSG UI strings (Chinese)
#pragma once

namespace str {

inline constexpr wchar_t kAppName[]        = L"TTSG";
inline constexpr wchar_t kMutexName[]      = L"Local\\TTSG_Instance";
inline constexpr wchar_t kMainClass[]      = L"TTSG_Main";
inline constexpr wchar_t kCountdownClass[] = L"TTSG_Countdown";
inline constexpr wchar_t kSettingsClass[]  = L"TTSG_Settings";
inline constexpr wchar_t kAlertMaskClass[] = L"TTSG_AlertMask";
inline constexpr wchar_t kAlertClass[]     = L"TTSG_Alert";
inline constexpr wchar_t kEvaClass[]       = L"TTSG_EvaCountdown";
inline constexpr wchar_t kFontFamily[]     = L"TTSG";
inline constexpr wchar_t kEvaDigitFont[]   = L"Digital-7 Mono";
inline constexpr wchar_t kEvaJpFont[]      = L"SimSun";
inline constexpr wchar_t kEvaLabelFont[]   = L"Arial";

// registry
inline constexpr wchar_t kRegAppKey[]      = L"Software\\TTSG";
inline constexpr wchar_t kRegAutorunKey[]  = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr wchar_t kRegStart[]       = L"StartMinutes";
inline constexpr wchar_t kRegEnd[]         = L"EndMinutes";
inline constexpr wchar_t kRegDuration[]    = L"DurationMinutes";
inline constexpr wchar_t kRegShowCount[]   = L"ShowCountdown";
inline constexpr wchar_t kRegMessage[]     = L"Message";
inline constexpr wchar_t kRegBgEnabled[]   = L"BackgroundEnabled";
inline constexpr wchar_t kRegBgColor[]     = L"BackgroundColor";
inline constexpr wchar_t kRegEvaEnabled[]  = L"EvaEnabled";
inline constexpr wchar_t kRegEvaLead[]     = L"EvaLeadMinutes";
inline constexpr wchar_t kRegEvaBgm[]      = L"EvaBgmPath";
inline constexpr wchar_t kRegEvaBgmLoop[]  = L"EvaBgmLoop";

// tray menu
inline constexpr wchar_t kTrayOpen[]       = L"打开设置…";
inline constexpr wchar_t kTrayCountdown[]  = L"显示倒计时";
inline constexpr wchar_t kTrayExit[]       = L"退出";

// goodbye popup message: built-in presets and the default
inline constexpr wchar_t kMsgDefault[] = L"Time to say goodbye!";
inline constexpr const wchar_t* const kBuiltinMsgs[] = {
    L"Time to say goodbye!",
    L"下班时间到了！",
    L"今天的班就上到这里了！",
};

// settings dialog
inline constexpr wchar_t kSettingsTitle[]  = L"TTSG 设置";
inline constexpr wchar_t kLabelRange[]     = L"考勤时间段：";
inline constexpr wchar_t kLabelFrom[]      = L"从";
inline constexpr wchar_t kLabelTo[]        = L"到";
inline constexpr wchar_t kLabelDuration[]  = L"倒计时时长：";
inline constexpr wchar_t kLabelMessage[]   = L"提醒文案：";
inline constexpr wchar_t kLabelBoot[]      = L"开机时间：";
inline constexpr wchar_t kLabelRemain[]    = L"剩余时间：";
inline constexpr wchar_t kAutorun[]        = L"开机自动运行";
inline constexpr wchar_t kBgCheck[]        = L"倒计时组件显示背景色";
inline constexpr wchar_t kBgColorTip[]     = L"选择背景颜色";
inline constexpr wchar_t kOk[]             = L"确定";
inline constexpr wchar_t kCancel[]         = L"取消";
inline constexpr wchar_t kReset[]          = L"重置";
inline constexpr wchar_t kResetTip[]       = L"清除所有注册表设置，"
                                             L"并将考勤时间段、倒计时时长、开机自动运行恢复为默认值。";
inline constexpr wchar_t kResetConfirm[]   = L"确定要重置所有设置吗？\n\n"
                                             L"将清除注册表中的全部设置，"
                                             L"并把各项设置恢复为默认值。";
inline constexpr wchar_t kNotFound[]       = L"未找到";
inline constexpr wchar_t kInvalidRange[]   = L"开始时间必须早于结束时间！";
inline constexpr wchar_t kRegistryError[]  = L"写入注册表失败！";
inline constexpr wchar_t kNoTime[]         = L"--:--";
inline constexpr wchar_t kEvaCheck[]       = L"启用 EVA 倒计时";
inline constexpr wchar_t kEvaLeadBefore[]  = L"提前";
inline constexpr wchar_t kEvaLeadAfter[]   = L"分钟弹出 EVA 倒计时";
inline constexpr wchar_t kInvalidEvaLead[] = L"EVA 倒计时提前时间必须在 1 到 1439 分钟之间！";
inline constexpr wchar_t kEvaBgmBrowse[]   = L"选择背景乐";
inline constexpr wchar_t kEvaBgmPlay[]     = L"播放";
inline constexpr wchar_t kEvaBgmStop[]     = L"停止";
// Segoe MDL2 Assets (built into Windows 10+): F5B0 = solid play triangle,
// E73B = solid stop square (E768/E71A are only their outlined variants).
inline constexpr wchar_t kEvaBgmGlyphFont[] = L"Segoe MDL2 Assets";
inline constexpr wchar_t kEvaBgmPlayGlyph[] = L"\uF5B0";
inline constexpr wchar_t kEvaBgmStopGlyph[] = L"\uE73B";
inline constexpr wchar_t kEvaBgmLoop[]     = L"循环播放";
inline constexpr wchar_t kEvaBgmTitle[]    = L"选择 BGM 文件";
inline constexpr wchar_t kEvaBgmError[]    = L"无法播放该 BGM 文件，"
                                             L"请检查文件是否存在以及格式是否受支持（如 MP3、WAV）。";
inline constexpr wchar_t kEvaBgmFilter[]   = L"音频文件 (*.mp3;*.wav)\0*.mp3;*.wav\0"
                                            L"所有文件 (*.*)\0*.*\0";

// EVA countdown panel labels (rendered by evacountdown.cpp)
inline constexpr wchar_t kEvaJpActive1[]   = L"活動限界";
inline constexpr wchar_t kEvaJpActive2[]   = L"まで";
inline constexpr wchar_t kEvaJpAfter[]     = L"あと";
inline constexpr wchar_t kEvaEnActive[]    = L"ACTIVE TIME REMAINING:";
inline constexpr wchar_t kEvaJpInternal[]  = L"内部";
inline constexpr wchar_t kEvaEnInternal[]  = L"INTERNAL";
inline constexpr wchar_t kEvaJpSystem[]    = L"主電源供給 システム";
inline constexpr wchar_t kEvaEnSystem[]    = L"MAIN ENERGY SUPPLY SYSTEM";
inline constexpr wchar_t kEvaJpExternal[]  = L"外部";
inline constexpr wchar_t kEvaEnExternal[]  = L"EXTERNAL";
inline constexpr wchar_t kEvaStop[]        = L"STOP";
inline constexpr wchar_t kEvaSlow[]        = L"SLOW";
inline constexpr wchar_t kEvaNormal[]      = L"NORMAL";
inline constexpr wchar_t kEvaRacing[]      = L"RACING";
inline constexpr wchar_t kEvaDanger[]      = L"DANGER";
inline constexpr wchar_t kEvaEmergency[]   = L"EMERGENCY";

} // namespace str
