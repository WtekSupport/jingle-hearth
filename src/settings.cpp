#include "settings.h"
#include "resource.h"
#include <commctrl.h>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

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

static void ReadString(HKEY hKey, const wchar_t* name, wchar_t* dst, size_t dstCount, const wchar_t* defVal)
{
    wchar_t buf[64]{};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    if (RegQueryValueExW(hKey, name, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size) == ERROR_SUCCESS &&
        type == REG_SZ && buf[0] != L'\0')
    {
        wcsncpy_s(dst, dstCount, buf, _TRUNCATE);
        return;
    }
    wcsncpy_s(dst, dstCount, defVal, _TRUNCATE);
}

static void WriteString(HKEY hKey, const wchar_t* name, const wchar_t* val)
{
    DWORD bytes = static_cast<DWORD>((wcslen(val) + 1) * sizeof(wchar_t));
    RegSetValueExW(hKey, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val), bytes);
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

    DWORD res = ReadDword(hKey, L"Resolution", static_cast<DWORD>(out.resolution));
    if (res > 3) res = 0;
    out.resolution = static_cast<ResolutionMode>(res);

    DWORD fps = ReadDword(hKey, L"FpsLimit", static_cast<DWORD>(out.fpsLimit));
    if (fps > 4) fps = 1;
    out.fpsLimit = static_cast<FpsLimit>(fps);

    DWORD fi = ReadDword(hKey, L"FireIntensity", static_cast<DWORD>(out.intensity));
    if (fi > 2) fi = 1;
    out.intensity = static_cast<FireIntensity>(fi);

    DWORD om = ReadDword(hKey, L"OtherMonitors", static_cast<DWORD>(out.otherMonitors));
    if (om > 1) om = 0;
    out.otherMonitors = static_cast<OtherMonitorsMode>(om);

    out.decorEnabled = ReadDword(hKey, L"DecorEnabled", out.decorEnabled ? 1 : 0) != 0;
    out.clockEnabled = ReadDword(hKey, L"ClockEnabled", out.clockEnabled ? 1 : 0) != 0;
    out.wallpaperSoundEnabled = ReadDword(hKey, L"WallpaperSound", out.wallpaperSoundEnabled ? 1 : 0) != 0;

    ReadString(hKey, L"BoxNameFolders", out.boxNameFolders, _countof(out.boxNameFolders), L"Folders & System");
    ReadString(hKey, L"BoxNameApps",    out.boxNameApps,    _countof(out.boxNameApps),    L"Apps");
    ReadString(hKey, L"BoxNameFiles",   out.boxNameFiles,   _countof(out.boxNameFiles),   L"Files & Media");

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
    WriteDword(hKey, L"Resolution", static_cast<DWORD>(s.resolution));
    WriteDword(hKey, L"FpsLimit", static_cast<DWORD>(s.fpsLimit));
    WriteDword(hKey, L"FireIntensity", static_cast<DWORD>(s.intensity));
    WriteDword(hKey, L"OtherMonitors", static_cast<DWORD>(s.otherMonitors));
    WriteDword(hKey, L"DecorEnabled", s.decorEnabled ? 1 : 0);
    WriteDword(hKey, L"ClockEnabled", s.clockEnabled ? 1 : 0);
    WriteDword(hKey, L"WallpaperSound", s.wallpaperSoundEnabled ? 1 : 0);

    WriteString(hKey, L"BoxNameFolders", s.boxNameFolders);
    WriteString(hKey, L"BoxNameApps",    s.boxNameApps);
    WriteString(hKey, L"BoxNameFiles",   s.boxNameFiles);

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
    SendDlgItemMessageW(hDlg, IDC_RESOLUTION_COMBO, CB_SETCURSEL, static_cast<WPARAM>(s.resolution), 0);
    SendDlgItemMessageW(hDlg, IDC_FPS_COMBO, CB_SETCURSEL, static_cast<WPARAM>(s.fpsLimit), 0);
    SendDlgItemMessageW(hDlg, IDC_INTENSITY_COMBO, CB_SETCURSEL, static_cast<WPARAM>(s.intensity), 0);
    SendDlgItemMessageW(hDlg, IDC_MONITORS_COMBO, CB_SETCURSEL, static_cast<WPARAM>(s.otherMonitors), 0);

    SetDlgItemTextW(hDlg, IDC_BOX_FOLDERS_EDIT, s.boxNameFolders);
    SetDlgItemTextW(hDlg, IDC_BOX_APPS_EDIT,    s.boxNameApps);
    SetDlgItemTextW(hDlg, IDC_BOX_FILES_EDIT,   s.boxNameFiles);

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
        SendMessageW(qCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Auto"));
        SendMessageW(qCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Low"));
        SendMessageW(qCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Medium"));
        SendMessageW(qCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"High"));

        HWND rCombo = GetDlgItem(hDlg, IDC_RESOLUTION_COMBO);
        SendMessageW(rCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Auto"));
        SendMessageW(rCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"50% (Performance)"));
        SendMessageW(rCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"75% (Balanced)"));
        SendMessageW(rCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"100% (Native)"));

        HWND fCombo = GetDlgItem(hDlg, IDC_FPS_COMBO);
        SendMessageW(fCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"24 FPS (Eco)"));
        SendMessageW(fCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"30 FPS (Balanced)"));
        SendMessageW(fCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"45 FPS"));
        SendMessageW(fCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"60 FPS (Smooth)"));
        SendMessageW(fCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Unlimited (VSync)"));

        HWND iCombo = GetDlgItem(hDlg, IDC_INTENSITY_COMBO);
        SendMessageW(iCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Smoldering embers"));
        SendMessageW(iCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Medium"));
        SendMessageW(iCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Large"));

        HWND mCombo = GetDlgItem(hDlg, IDC_MONITORS_COMBO);
        SendMessageW(mCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Glow"));
        SendMessageW(mCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Black"));

        SendDlgItemMessageW(hDlg, IDC_BOX_FOLDERS_EDIT, EM_SETLIMITTEXT, 63, 0);
        SendDlgItemMessageW(hDlg, IDC_BOX_APPS_EDIT,    EM_SETLIMITTEXT, 63, 0);
        SendDlgItemMessageW(hDlg, IDC_BOX_FILES_EDIT,   EM_SETLIMITTEXT, 63, 0);

        ApplySettingsToControls(hDlg, ctx->temp);
#ifdef FIREPLACE_WALLPAPER
        SetWindowTextW(hDlg, L"Settings — Fireplace Wallpaper");
#endif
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
            SendDlgItemMessageW(hDlg, IDC_BOX_FOLDERS_EDIT, EM_SETLIMITTEXT, 63, 0);
        SendDlgItemMessageW(hDlg, IDC_BOX_APPS_EDIT,    EM_SETLIMITTEXT, 63, 0);
        SendDlgItemMessageW(hDlg, IDC_BOX_FILES_EDIT,   EM_SETLIMITTEXT, 63, 0);

        ApplySettingsToControls(hDlg, ctx->temp);
            return TRUE;

        case IDOK:
        {
            int mv = static_cast<int>(SendDlgItemMessageW(hDlg, IDC_MUSIC_VOL_SLIDER, TBM_GETPOS, 0, 0));
            int fv = static_cast<int>(SendDlgItemMessageW(hDlg, IDC_FIRE_VOL_SLIDER, TBM_GETPOS, 0, 0));
            ctx->temp.musicVolume = (mv < 0) ? 0 : (mv > 100 ? 100 : mv);
            ctx->temp.fireVolume  = (fv < 0) ? 0 : (fv > 100 ? 100 : fv);

            LRESULT qSel = SendDlgItemMessageW(hDlg, IDC_QUALITY_COMBO, CB_GETCURSEL, 0, 0);
            ctx->temp.quality = (qSel >= 0 && qSel <= 3) ? static_cast<QualityMode>(qSel) : QualityMode::Auto;

            LRESULT rSel = SendDlgItemMessageW(hDlg, IDC_RESOLUTION_COMBO, CB_GETCURSEL, 0, 0);
            ctx->temp.resolution = (rSel >= 0 && rSel <= 3) ? static_cast<ResolutionMode>(rSel) : ResolutionMode::Auto;

            LRESULT fSel = SendDlgItemMessageW(hDlg, IDC_FPS_COMBO, CB_GETCURSEL, 0, 0);
            ctx->temp.fpsLimit = (fSel >= 0 && fSel <= 4) ? static_cast<FpsLimit>(fSel) : FpsLimit::Fps30;

            LRESULT iSel = SendDlgItemMessageW(hDlg, IDC_INTENSITY_COMBO, CB_GETCURSEL, 0, 0);
            ctx->temp.intensity = (iSel >= 0 && iSel <= 2) ? static_cast<FireIntensity>(iSel) : FireIntensity::Calm;

            LRESULT mSel = SendDlgItemMessageW(hDlg, IDC_MONITORS_COMBO, CB_GETCURSEL, 0, 0);
            ctx->temp.otherMonitors = (mSel >= 0 && mSel <= 1) ? static_cast<OtherMonitorsMode>(mSel) : OtherMonitorsMode::Glow;

            ctx->temp.decorEnabled = IsDlgButtonChecked(hDlg, IDC_DECOR_CHECK) == BST_CHECKED;
            ctx->temp.clockEnabled = IsDlgButtonChecked(hDlg, IDC_CLOCK_CHECK) == BST_CHECKED;

            auto readBoxName = [&](int ctrlId, wchar_t* dst, size_t dstCount, const wchar_t* fallback) {
                wchar_t buf[64]{};
                GetDlgItemTextW(hDlg, ctrlId, buf, static_cast<int>(_countof(buf)));
                const wchar_t* p = buf;
                while (*p == L' ' || *p == L'\t') ++p;
                if (*p == L'\0')
                    wcsncpy_s(dst, dstCount, fallback, _TRUNCATE);
                else
                    wcsncpy_s(dst, dstCount, p, _TRUNCATE);
            };
            readBoxName(IDC_BOX_FOLDERS_EDIT, ctx->temp.boxNameFolders, _countof(ctx->temp.boxNameFolders), L"Folders & System");
            readBoxName(IDC_BOX_APPS_EDIT,    ctx->temp.boxNameApps,    _countof(ctx->temp.boxNameApps),    L"Apps");
            readBoxName(IDC_BOX_FILES_EDIT,   ctx->temp.boxNameFiles,   _countof(ctx->temp.boxNameFiles),   L"Files & Media");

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
