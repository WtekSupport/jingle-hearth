#include "settings.h"
#include "resource.h"
#include <commctrl.h>
#include <cstdio>

static const wchar_t* kRegPath = L"Software\\Fireplace";

static DWORD ReadDword(HKEY hKey, const wchar_t* name, DWORD defVal)
{
    DWORD val = defVal;
    DWORD size = sizeof(DWORD);
    DWORD type = 0;
    if (RegQueryValueExW(hKey, name, nullptr, &type, reinterpret_cast<BYTE*>(&val), &size) == ERROR_SUCCESS &&
        type == REG_DWORD)
    {
        return val;
    }
    return defVal;
}

static void WriteDword(HKEY hKey, const wchar_t* name, DWORD val)
{
    RegSetValueExW(hKey, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(DWORD));
}

void LoadSettings(Settings& out)
{
    out = Settings::Defaults();
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
        return;

    int mv = static_cast<int>(ReadDword(hKey, L"MusicVolume", out.musicVolume));
    int fv = static_cast<int>(ReadDword(hKey, L"FireVolume", out.fireVolume));
    out.musicVolume = (mv < 0) ? 0 : (mv > 100 ? 100 : mv);
    out.fireVolume  = (fv < 0) ? 0 : (fv > 100 ? 100 : fv);

    DWORD q = ReadDword(hKey, L"Quality", static_cast<DWORD>(out.quality));
    if (q > 3) q = 0;
    out.quality = static_cast<QualityMode>(q);

    DWORD fi = ReadDword(hKey, L"FireIntensity", static_cast<DWORD>(out.intensity));
    if (fi > 2) fi = 1;
    out.intensity = static_cast<FireIntensity>(fi);

    DWORD om = ReadDword(hKey, L"OtherMonitors", static_cast<DWORD>(out.otherMonitors));
    if (om > 1) om = 0;
    out.otherMonitors = static_cast<OtherMonitorsMode>(om);

    out.decorEnabled = ReadDword(hKey, L"DecorEnabled", out.decorEnabled ? 1 : 0) != 0;
    out.clockEnabled = ReadDword(hKey, L"ClockEnabled", out.clockEnabled ? 1 : 0) != 0;

    RegCloseKey(hKey);
}

void SaveSettings(const Settings& s)
{
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegPath, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS)
        return;

    WriteDword(hKey, L"MusicVolume", static_cast<DWORD>(s.musicVolume));
    WriteDword(hKey, L"FireVolume", static_cast<DWORD>(s.fireVolume));
    WriteDword(hKey, L"Quality", static_cast<DWORD>(s.quality));
    WriteDword(hKey, L"FireIntensity", static_cast<DWORD>(s.intensity));
    WriteDword(hKey, L"OtherMonitors", static_cast<DWORD>(s.otherMonitors));
    WriteDword(hKey, L"DecorEnabled", s.decorEnabled ? 1 : 0);
    WriteDword(hKey, L"ClockEnabled", s.clockEnabled ? 1 : 0);

    RegCloseKey(hKey);
}

struct DialogCtx
{
    Settings temp;
};

static void UpdatePercentLabel(HWND hDlg, int labelId, int val)
{
    wchar_t buf[16];
    swprintf_s(buf, L"%d%%", val);
    SetDlgItemTextW(hDlg, labelId, buf);
}

static void ApplySettingsToControls(HWND hDlg, const Settings& s)
{
    SendDlgItemMessageW(hDlg, IDC_MUSIC_VOL_SLIDER, TBM_SETPOS, TRUE, s.musicVolume);
    UpdatePercentLabel(hDlg, IDC_MUSIC_VOL_VALUE, s.musicVolume);

    SendDlgItemMessageW(hDlg, IDC_FIRE_VOL_SLIDER, TBM_SETPOS, TRUE, s.fireVolume);
    UpdatePercentLabel(hDlg, IDC_FIRE_VOL_VALUE, s.fireVolume);

    SendDlgItemMessageW(hDlg, IDC_QUALITY_COMBO, CB_SETCURSEL, static_cast<WPARAM>(s.quality), 0);
    SendDlgItemMessageW(hDlg, IDC_INTENSITY_COMBO, CB_SETCURSEL, static_cast<WPARAM>(s.intensity), 0);
    SendDlgItemMessageW(hDlg, IDC_MONITORS_COMBO, CB_SETCURSEL, static_cast<WPARAM>(s.otherMonitors), 0);

    CheckDlgButton(hDlg, IDC_DECOR_CHECK, s.decorEnabled ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(hDlg, IDC_CLOCK_CHECK, s.clockEnabled ? BST_CHECKED : BST_UNCHECKED);
}

static INT_PTR CALLBACK SettingsDlgProc(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
    DialogCtx* ctx = reinterpret_cast<DialogCtx*>(GetWindowLongPtrW(hDlg, GWLP_USERDATA));

    switch (msg)
    {
    case WM_INITDIALOG:
    {
        ctx = reinterpret_cast<DialogCtx*>(lParam);
        SetWindowLongPtrW(hDlg, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));

        SendDlgItemMessageW(hDlg, IDC_MUSIC_VOL_SLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendDlgItemMessageW(hDlg, IDC_MUSIC_VOL_SLIDER, TBM_SETTICFREQ, 10, 0);
        SendDlgItemMessageW(hDlg, IDC_FIRE_VOL_SLIDER, TBM_SETRANGE, TRUE, MAKELPARAM(0, 100));
        SendDlgItemMessageW(hDlg, IDC_FIRE_VOL_SLIDER, TBM_SETTICFREQ, 10, 0);

        HWND qCombo = GetDlgItem(hDlg, IDC_QUALITY_COMBO);
        SendMessageW(qCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Авто"));
        SendMessageW(qCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Низкое"));
        SendMessageW(qCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Среднее"));
        SendMessageW(qCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Высокое"));

        HWND iCombo = GetDlgItem(hDlg, IDC_INTENSITY_COMBO);
        SendMessageW(iCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Тлеющий"));
        SendMessageW(iCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Спокойный"));
        SendMessageW(iCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Яркий"));

        HWND mCombo = GetDlgItem(hDlg, IDC_MONITORS_COMBO);
        SendMessageW(mCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Отсвет"));
        SendMessageW(mCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Чёрный"));

        ApplySettingsToControls(hDlg, ctx->temp);
        return TRUE;
    }

    case WM_HSCROLL:
    {
        if (!ctx) break;
        HWND src = reinterpret_cast<HWND>(lParam);
        if (src == GetDlgItem(hDlg, IDC_MUSIC_VOL_SLIDER))
        {
            ctx->temp.musicVolume = static_cast<int>(SendMessageW(src, TBM_GETPOS, 0, 0));
            UpdatePercentLabel(hDlg, IDC_MUSIC_VOL_VALUE, ctx->temp.musicVolume);
        }
        else if (src == GetDlgItem(hDlg, IDC_FIRE_VOL_SLIDER))
        {
            ctx->temp.fireVolume = static_cast<int>(SendMessageW(src, TBM_GETPOS, 0, 0));
            UpdatePercentLabel(hDlg, IDC_FIRE_VOL_VALUE, ctx->temp.fireVolume);
        }
        return TRUE;
    }

    case WM_COMMAND:
    {
        if (!ctx) break;
        switch (LOWORD(wParam))
        {
        case IDC_DEFAULTS_BTN:
            ctx->temp = Settings::Defaults();
            ApplySettingsToControls(hDlg, ctx->temp);
            return TRUE;

        case IDOK:
        {
            ctx->temp.musicVolume = static_cast<int>(SendDlgItemMessageW(hDlg, IDC_MUSIC_VOL_SLIDER, TBM_GETPOS, 0, 0));
            ctx->temp.fireVolume  = static_cast<int>(SendDlgItemMessageW(hDlg, IDC_FIRE_VOL_SLIDER, TBM_GETPOS, 0, 0));
            ctx->temp.quality     = static_cast<QualityMode>(SendDlgItemMessageW(hDlg, IDC_QUALITY_COMBO, CB_GETCURSEL, 0, 0));
            ctx->temp.intensity   = static_cast<FireIntensity>(SendDlgItemMessageW(hDlg, IDC_INTENSITY_COMBO, CB_GETCURSEL, 0, 0));
            ctx->temp.otherMonitors = static_cast<OtherMonitorsMode>(SendDlgItemMessageW(hDlg, IDC_MONITORS_COMBO, CB_GETCURSEL, 0, 0));
            ctx->temp.decorEnabled = IsDlgButtonChecked(hDlg, IDC_DECOR_CHECK) == BST_CHECKED;
            ctx->temp.clockEnabled = IsDlgButtonChecked(hDlg, IDC_CLOCK_CHECK) == BST_CHECKED;
            EndDialog(hDlg, IDOK);
            return TRUE;
        }

        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        }
        break;
    }
    }
    return FALSE;
}

bool ShowSettingsDialog(HINSTANCE hInst, HWND parent, Settings& s)
{
    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    DialogCtx ctx{ s };
    INT_PTR res = DialogBoxParamW(hInst, MAKEINTRESOURCEW(IDD_SETTINGS), parent, SettingsDlgProc, reinterpret_cast<LPARAM>(&ctx));
    if (res == IDOK)
    {
        s = ctx.temp;
        SaveSettings(s);
        return true;
    }
    return false;
}
