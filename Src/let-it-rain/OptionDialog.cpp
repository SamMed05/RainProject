#include "OptionDialog.h"

#include <d2d1.h>

#include "DarkMode.h"
#include "loc.h"
#include "Resource.h"
#include "SettingsManager.h"
#include "WeatherManager.h"

OptionsDialog* OptionsDialog::pThis;
std::vector<CallBackWindow*> OptionsDialog::subscribers;

OptionsDialog::OptionsDialog(const HINSTANCE hInstance,
                             const int maxParticles,
                             const int windDirection,
                             const COLORREF particleColor,
                             const ParticleType partType,
                             const bool startWithWindows,
                             const bool allowHide,
                             const bool simpleSnowHeap,
                             const bool autoWeather,
                             const std::wstring& manualLocation,
                             const int autoWeatherIntervalMinutes)
	: hInstance(hInstance),
	  hDialog(nullptr),
	  MaxParticles(maxParticles),
	  WindDirection(windDirection),
	  ParticleColor(particleColor),
	  PartType(partType),
	  StartWithWindows(startWithWindows),
	  AllowHide(allowHide),
	  SimpleSnowHeap(simpleSnowHeap),
	  AutoWeather(autoWeather),
	  ManualLocation(manualLocation),
	  AutoWeatherIntervalMinutes(autoWeatherIntervalMinutes)
{
	pThis = this;
}

// Rain mode shows the Wind Direction controls; Snow mode replaces them with the
// "Simple snow heap" checkbox in the same spot.
static void SetSnowUiVisible(const HWND hWnd, const bool snow)
{
	const int windControls[] = {
		IDC_STATIC_WIND, IDC_SLIDER2, IDC_STATIC_WIND_LEFT, IDC_STATIC_WIND_RIGHT
	};
	for (const int id : windControls)
	{
		ShowWindow(GetDlgItem(hWnd, id), snow ? SW_HIDE : SW_SHOW);
	}
	ShowWindow(GetDlgItem(hWnd, IDC_CHECK_SIMPLE_SNOW), snow ? SW_SHOW : SW_HIDE);
}

// Every visible string on this dialog, in one place. The strings themselves
// live in Localization\translations.csv; see loc.h.
//
// The .rc still carries the English, which is what the dialog editor shows.
static void LocalizeDialog(const HWND hWnd)
{
	SetWindowText(hWnd, T(IDS_SETTINGS_TITLE));

	static const struct { int ctrl; UINT ids; } items[] = {
		{ IDC_RADIO1,                IDS_RAIN },
		{ IDC_RADIO2,                IDS_SNOW },
		{ IDC_STATIC_INTENSITY,      IDS_INTENSITY },
		{ IDC_STATIC_INTENSITY_LOW,  IDS_INTENSITY_LOW },
		{ IDC_STATIC_INTENSITY_HIGH, IDS_INTENSITY_HIGH },
		{ IDC_STATIC_WIND,           IDS_WIND },
		{ IDC_STATIC_WIND_LEFT,      IDS_WIND_LEFT },
		{ IDC_STATIC_WIND_RIGHT,     IDS_WIND_RIGHT },
		{ IDC_CHECK_SIMPLE_SNOW,     IDS_SIMPLE_SNOW },
		{ IDC_BUTTON_SHOW_COLOR,     IDS_CHANGE_COLOR },
		{ IDC_CHECK_AUTO_WEATHER,    IDS_AUTO_WEATHER },
		{ IDC_STATIC_LOC,            IDS_LOCATION_LABEL },
		{ IDC_BUTTON_SEARCH_LOC,     IDS_SEARCH_BUTTON },
		{ IDC_CHECK_ALLOW_HIDE,      IDS_ALLOW_HIDE },
		{ IDC_CHECK_STARTUP,         IDS_STARTUP },
	};
	for (const auto& item : items)
	{
		SetDlgItemText(hWnd, item.ctrl, T(item.ids));
	}
}

void OptionsDialog::SubscribeToChange(CallBackWindow* subscriber)
{
	subscribers.push_back(subscriber);
}

bool OptionsDialog::Create()
{
	INITCOMMONCONTROLSEX icex;
	icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
	icex.dwICC = ICC_BAR_CLASSES;
	InitCommonControlsEx(&icex);

	hDialog = CreateDialogParam(hInstance, MAKEINTRESOURCE(IDD_DIALOGB), nullptr, reinterpret_cast<DLGPROC>(DialogProc), 0);
	if (!hDialog)
	{
		return false;
	}
	return true;
}

void OptionsDialog::Show() const
{
	ShowWindow(hDialog, SW_SHOW);
	SetForegroundWindow(hDialog);
	if (AutoWeather)
	{
		const_cast<OptionsDialog*>(this)->RefreshWeatherStatus();
	}
}

void OptionsDialog::ApplyTheme() const
{
	if (hDialog) ThemeDialog(hDialog);
}

void OptionsDialog::RefreshWeatherStatus()
{
	if (!hDialog) return;
	SetDlgItemText(hDialog, IDC_STATIC_WEATHER_STATUS, T(IDS_WEATHER_DETECTING));
	WeatherManager::FetchWeatherAsync(ManualLocation, [](const WeatherReport& report)
	{
		if (pThis && pThis->hDialog)
		{
			// Store raw status text to restore it after the checkmark expires
			pThis->lastStatusText = report.statusText;
			
			std::wstring displayText = report.statusText;
			if (report.success)
			{
				// Append visual checkmark feedback (✓)
				displayText += L" \u2713";
				// Trigger a 2-second timer to clear the checkmark
				SetTimer(pThis->hDialog, TIMER_REMOVE_TICK, 2000, nullptr);
			}

			SetDlgItemText(pThis->hDialog, IDC_STATIC_WEATHER_STATUS, displayText.c_str());

			if (report.success)
			{
				if (pThis->ManualLocation.empty() && !report.locationName.empty())
				{
					SetDlgItemText(pThis->hDialog, IDC_EDIT_LOCATION, report.locationName.c_str());
				}
			}
			if (pThis->AutoWeather)
			{
				if (report.status == WeatherStatus::RAIN)
				{
					pThis->PartType = RAIN;
					SendMessage(GetDlgItem(pThis->hDialog, IDC_RADIO1), BM_SETCHECK, BST_CHECKED, 0);
					SendMessage(GetDlgItem(pThis->hDialog, IDC_RADIO2), BM_SETCHECK, BST_UNCHECKED, 0);
					SetSnowUiVisible(pThis->hDialog, false);
				}
				else if (report.status == WeatherStatus::SNOW)
				{
					pThis->PartType = SNOW;
					SendMessage(GetDlgItem(pThis->hDialog, IDC_RADIO1), BM_SETCHECK, BST_UNCHECKED, 0);
					SendMessage(GetDlgItem(pThis->hDialog, IDC_RADIO2), BM_SETCHECK, BST_CHECKED, 0);
					SetSnowUiVisible(pThis->hDialog, true);
				}
				else if (report.status == WeatherStatus::CLEAR)
				{
					pThis->PartType = NONE;
					SendMessage(GetDlgItem(pThis->hDialog, IDC_RADIO1), BM_SETCHECK, BST_UNCHECKED, 0);
					SendMessage(GetDlgItem(pThis->hDialog, IDC_RADIO2), BM_SETCHECK, BST_UNCHECKED, 0);
				}
				for (CallBackWindow* subscriber : subscribers)
				{
					subscriber->UpdateParticleType(pThis->PartType);
				}
			}
		}
	});
}

static LRESULT CALLBACK LocationEditSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, 
                                                 LPARAM lParam, UINT_PTR /*uIdSubclass*/, DWORD_PTR /*dwRefData*/)
{
    if (uMsg == WM_KEYDOWN && wParam == VK_RETURN)
    {
        HWND hDlg = GetParent(hWnd);
        // Simulate click on search button
        SendMessage(hDlg, WM_COMMAND, MAKEWPARAM(IDC_BUTTON_SEARCH_LOC, BN_CLICKED), 
                    reinterpret_cast<LPARAM>(GetDlgItem(hDlg, IDC_BUTTON_SEARCH_LOC)));
        return 0; // Prevent Windows acoustic beep
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK OptionsDialog::DialogProc(const HWND hWnd, const UINT message, const WPARAM wParam,
                                           const LPARAM lParam)
{
	switch (message)
	{
	case WM_INITDIALOG:
		{
			pThis->hDialog = hWnd;
			// Before anything measures or paints a control.
			LocalizeDialog(hWnd);

			// Load and set the window icon (for both title bar and taskbar)
			HICON hIcon = LoadIcon(pThis->hInstance, MAKEINTRESOURCE(IDI_RAINCPPDXGI));
			SendMessage(hWnd, WM_SETICON, ICON_BIG, (LPARAM)hIcon);
			SendMessage(hWnd, WM_SETICON, ICON_SMALL, (LPARAM)hIcon);

			SendMessage(GetDlgItem(hWnd, IDC_SLIDER), TBM_SETRANGE, TRUE, MAKELONG(5, 50));
			SendMessage(GetDlgItem(hWnd, IDC_SLIDER2), TBM_SETRANGE, TRUE, MAKELONG(-5, 5));

			SendMessage(GetDlgItem(hWnd, IDC_SLIDER), TBM_SETPOS, TRUE, pThis->MaxParticles);
			SendMessage(GetDlgItem(hWnd, IDC_SLIDER2), TBM_SETPOS, TRUE, pThis->WindDirection);

			if (pThis->PartType == RAIN)
			{
				SendMessage(GetDlgItem(hWnd, IDC_RADIO1), BM_SETCHECK, BST_CHECKED, 0);
			}
			else if (pThis->PartType == SNOW)
			{
				SendMessage(GetDlgItem(hWnd, IDC_RADIO2), BM_SETCHECK, BST_CHECKED, 0);
			}

			// Initialize the simple-snow-heap checkbox and show the correct
			// control group for the current particle type.
			SendMessage(GetDlgItem(hWnd, IDC_CHECK_SIMPLE_SNOW), BM_SETCHECK,
				pThis->SimpleSnowHeap ? BST_CHECKED : BST_UNCHECKED, 0);
			SetSnowUiVisible(hWnd, pThis->PartType == SNOW);

			// Initialize startup checkbox
			SendMessage(GetDlgItem(hWnd, IDC_CHECK_STARTUP), BM_SETCHECK,
				pThis->StartWithWindows ? BST_CHECKED : BST_UNCHECKED, 0);

			// Initialize allow hide checkbox
			SendMessage(GetDlgItem(hWnd, IDC_CHECK_ALLOW_HIDE), BM_SETCHECK,
				pThis->AllowHide ? BST_CHECKED : BST_UNCHECKED, 0);

			// Initialize location edit box
			SetDlgItemText(hWnd, IDC_EDIT_LOCATION, pThis->ManualLocation.c_str());

			// Initialize auto weather checkbox
			SendMessage(GetDlgItem(hWnd, IDC_CHECK_AUTO_WEATHER), BM_SETCHECK,
				pThis->AutoWeather ? BST_CHECKED : BST_UNCHECKED, 0);

			EnableWindow(GetDlgItem(hWnd, IDC_RADIO1), !pThis->AutoWeather);
			EnableWindow(GetDlgItem(hWnd, IDC_RADIO2), !pThis->AutoWeather);

			// Set initial interval value and match AutoWeather enable/disable state
			SetDlgItemInt(hWnd, IDC_EDIT_AUTO_WEATHER_INTERVAL, pThis->AutoWeatherIntervalMinutes, FALSE);
			EnableWindow(GetDlgItem(hWnd, IDC_EDIT_AUTO_WEATHER_INTERVAL), pThis->AutoWeather);

			if (pThis->AutoWeather)
			{
				pThis->RefreshWeatherStatus();
			}
			else
			{
				SetDlgItemText(hWnd, IDC_STATIC_WEATHER_STATUS, L"");
			}

			// Same as the About box: no focus rectangle on whichever control the
			// dialog manager happens to focus, until the user reaches for Tab.
			SendMessage(hWnd, WM_UPDATEUISTATE, MAKEWPARAM(UIS_SET, UISF_HIDEFOCUS), 0);
			SetWindowSubclass(GetDlgItem(hWnd, IDC_EDIT_LOCATION), LocationEditSubclassProc, 0, 0);

			ThemeDialog(hWnd);
		}
		return TRUE;
	case WM_TIMER:
		if (wParam == TIMER_REMOVE_TICK)
		{
			KillTimer(hWnd, TIMER_REMOVE_TICK);
			// Restore original weather status text without the checkmark
			SetDlgItemText(hWnd, IDC_STATIC_WEATHER_STATUS, pThis->lastStatusText.c_str());
			return TRUE;
		}
		return FALSE;
	case WM_NOTIFY:
		{
			// Check boxes and radio buttons paint their own label and ignore the
			// colour WM_CTLCOLORSTATIC returns, so in dark mode they come here.
			LRESULT drawResult = 0;
			if (DarkModeButtonCustomDraw(lParam, &drawResult))
			{
				SetWindowLongPtr(hWnd, DWLP_MSGRESULT, drawResult);
				return TRUE;
			}
			return FALSE;
		}
	case WM_HSCROLL:
		if (reinterpret_cast<HWND>(lParam) == GetDlgItem(hWnd, IDC_SLIDER))
		{
			// TBM_GETPOS returns the position in an LRESULT; this trackbar's
			// range is 5..50, so narrowing to int cannot lose anything.
			const int pos = static_cast<int>(SendMessage(GetDlgItem(hWnd, IDC_SLIDER), TBM_GETPOS, 0, 0));
			for (CallBackWindow* subscriber : subscribers)
			{
				subscriber->UpdateParticleCount(pos);
			}
		}
		else if (reinterpret_cast<HWND>(lParam) == GetDlgItem(hWnd, IDC_SLIDER2))
		{
			// Same again; this one's range is -5..5.
			const int pos = static_cast<int>(SendMessage(GetDlgItem(hWnd, IDC_SLIDER2), TBM_GETPOS, 0, 0));
			for (CallBackWindow* subscriber : subscribers)
			{
				subscriber->UpdateWindDirection(pos);
			}
		}
		return TRUE;
	case WM_COMMAND:
	{
		const int controlId = LOWORD(wParam);
		const bool searchByEnter = controlId == IDOK && GetFocus() == GetDlgItem(hWnd, IDC_EDIT_LOCATION);
		if (controlId == IDC_BUTTON_SHOW_COLOR)
		{
			CHOOSECOLOR cc;
			static COLORREF acrCustClr[16]; // array of custom colors 
			ZeroMemory(&cc, sizeof(cc));
			cc.lStructSize = sizeof(cc);
			cc.hwndOwner = hWnd;
			cc.lpCustColors = static_cast<LPDWORD>(acrCustClr);
			cc.rgbResult = pThis->ParticleColor;
			cc.Flags = CC_FULLOPEN | CC_RGBINIT;

			if (ChooseColor(&cc) == TRUE)
			{
				pThis->ParticleColor = cc.rgbResult;
				for (CallBackWindow* subscriber : subscribers)
				{
					subscriber->UpdateParticleColor(pThis->ParticleColor);
				}
			}
		}
		else if (controlId == IDC_RADIO1 && HIWORD(wParam) == BN_CLICKED)
		{
			SetSnowUiVisible(hWnd, false);
			pThis->PartType = RAIN;
			for (CallBackWindow* subscriber : subscribers)
			{
				subscriber->UpdateParticleType(pThis->PartType);
			}
		}
		else if (controlId == IDC_RADIO2 && HIWORD(wParam) == BN_CLICKED)
		{
			SetSnowUiVisible(hWnd, true);
			pThis->PartType = SNOW;
			for (CallBackWindow* subscriber : subscribers)
			{
				subscriber->UpdateParticleType(pThis->PartType);
			}
		}
		else if (controlId == IDC_CHECK_STARTUP && HIWORD(wParam) == BN_CLICKED)
		{
			const bool isChecked = SendMessage(GetDlgItem(hWnd, IDC_CHECK_STARTUP), BM_GETCHECK, 0, 0) == BST_CHECKED;
			// Windows can veto this (Task Manager > Startup apps), so follow the result, not the click.
			pThis->StartWithWindows = SettingsManager::SetStartupEnabled(isChecked);
			if (pThis->StartWithWindows != isChecked)
			{
				// ponytail: silent snap-back; add a "Windows is blocking this" prompt if users report confusion.
				SendMessage(GetDlgItem(hWnd, IDC_CHECK_STARTUP), BM_SETCHECK,
					pThis->StartWithWindows ? BST_CHECKED : BST_UNCHECKED, 0);
			}
		}
		else if (controlId == IDC_CHECK_ALLOW_HIDE && HIWORD(wParam) == BN_CLICKED)
		{
			const LRESULT checkState = SendMessage(GetDlgItem(hWnd, IDC_CHECK_ALLOW_HIDE), BM_GETCHECK, 0, 0);
			pThis->AllowHide = (checkState == BST_CHECKED);
			for (CallBackWindow* subscriber : subscribers)
			{
				subscriber->UpdateAllowHide(pThis->AllowHide);
			}
		}
		else if (controlId == IDC_CHECK_SIMPLE_SNOW && HIWORD(wParam) == BN_CLICKED)
		{
			const LRESULT checkState = SendMessage(GetDlgItem(hWnd, IDC_CHECK_SIMPLE_SNOW), BM_GETCHECK, 0, 0);
			pThis->SimpleSnowHeap = (checkState == BST_CHECKED);
			for (CallBackWindow* subscriber : subscribers)
			{
				subscriber->UpdateSnowHeapMode(pThis->SimpleSnowHeap);
			}
		}
		else if ((controlId == IDC_BUTTON_SEARCH_LOC && HIWORD(wParam) == BN_CLICKED) || searchByEnter)
		{
			wchar_t locBuf[256] = {};
			GetDlgItemText(hWnd, IDC_EDIT_LOCATION, locBuf, 256);
			pThis->ManualLocation = locBuf;
			for (CallBackWindow* subscriber : subscribers)
			{
				subscriber->UpdateManualLocation(pThis->ManualLocation);
			}
			pThis->RefreshWeatherStatus();
		}
		else if (controlId == IDC_CHECK_AUTO_WEATHER && HIWORD(wParam) == BN_CLICKED)
		{
			const LRESULT checkState = SendMessage(GetDlgItem(hWnd, IDC_CHECK_AUTO_WEATHER), BM_GETCHECK, 0, 0);
			pThis->AutoWeather = (checkState == BST_CHECKED);
			EnableWindow(GetDlgItem(hWnd, IDC_RADIO1), !pThis->AutoWeather);
			EnableWindow(GetDlgItem(hWnd, IDC_RADIO2), !pThis->AutoWeather);
			EnableWindow(GetDlgItem(hWnd, IDC_EDIT_AUTO_WEATHER_INTERVAL), pThis->AutoWeather); // Call for the interval edit control

			for (CallBackWindow* subscriber : subscribers)
			{
				subscriber->UpdateAutoWeather(pThis->AutoWeather);
			}
			if (pThis->AutoWeather)
			{
				pThis->RefreshWeatherStatus();
			}
			else
			{
				pThis->PartType = (SendMessage(GetDlgItem(hWnd, IDC_RADIO2), BM_GETCHECK, 0, 0) == BST_CHECKED) ? SNOW : RAIN;
				SendMessage(GetDlgItem(hWnd, pThis->PartType == SNOW ? IDC_RADIO2 : IDC_RADIO1), BM_SETCHECK, BST_CHECKED, 0);
				SetSnowUiVisible(hWnd, pThis->PartType == SNOW);
				for (CallBackWindow* subscriber : subscribers)
				{
					subscriber->UpdateParticleType(pThis->PartType);
				}
				SetDlgItemText(hWnd, IDC_STATIC_WEATHER_STATUS, L"");
			}
		}
		else if (controlId == IDC_EDIT_AUTO_WEATHER_INTERVAL && HIWORD(wParam) == EN_CHANGE)
		{
			BOOL translated = FALSE;
			UINT val = GetDlgItemInt(hWnd, IDC_EDIT_AUTO_WEATHER_INTERVAL, &translated, FALSE);
			if (translated && val > 0)
			{
				pThis->AutoWeatherIntervalMinutes = static_cast<int>(val);
				for (CallBackWindow* subscriber : subscribers)
				{
					subscriber->UpdateAutoWeatherInterval(pThis->AutoWeatherIntervalMinutes);
				}
			}
		}
		return TRUE;
	}
	// Windows themes a control's glyphs once ThemeDialog has named the dark
	// theme class, but it never paints the surface behind them. That is what
	// these do. Returning the brush handle from a dialog procedure is the
	// documented way to set it.
	case WM_CTLCOLORDLG:
		return reinterpret_cast<LRESULT>(ThemeBrush());
	case WM_CTLCOLOREDIT:
		SetBkMode(reinterpret_cast<HDC>(wParam), OPAQUE);
		SetBkColor(reinterpret_cast<HDC>(wParam), IsDarkMode() ? DARK_BG : GetSysColor(COLOR_WINDOW));
		SetTextColor(reinterpret_cast<HDC>(wParam), IsDarkMode() ? DARK_FG : GetSysColor(COLOR_WINDOWTEXT));
		return reinterpret_cast<LRESULT>(ThemeBrush());
	case WM_CTLCOLORSTATIC: // labels, and the text beside a checkbox or radio
	case WM_CTLCOLORBTN:
		SetBkMode(reinterpret_cast<HDC>(wParam), TRANSPARENT);
		// GetSysColor rather than a literal in light mode, so high contrast
		// themes still come out readable.
		SetTextColor(reinterpret_cast<HDC>(wParam),
		             IsDarkMode() ? DARK_FG : GetSysColor(COLOR_WINDOWTEXT));
		return reinterpret_cast<LRESULT>(ThemeBrush());
	case WM_CLOSE:
		ShowWindow(hWnd, SW_HIDE);
		return TRUE;
	default: ;
	}
	return FALSE;
}
