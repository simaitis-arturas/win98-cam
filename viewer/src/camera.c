/* camera.c - CAMERA.EXE: a small camera program for Windows 98.
 *
 * Shows the live picture from any Video for Windows camera (avicap32: every
 * capture driver Windows lists, the VAIO's built-in camera once its driver
 * is a VfW one), takes pictures (BMP) and records video (AVI) into
 * My Documents\Camera. No C runtime: runs on a bare Windows 98.
 */
#include <windows.h>
#include <vfw.h>

#define APP_NAME    "Camera"
#define REG_KEY     "Software\\WIN98PC\\Camera"
#define MAX_DEVS    10
#define STATUS_H    22

enum {
    ID_DEV0 = 100,              /* ..ID_DEV0 + MAX_DEVS - 1: the cameras */
    ID_REFRESH = 120,
    ID_PICTURE, ID_RECORD, ID_FOLDER, ID_EXIT,
    ID_SOURCE, ID_FORMAT, ID_DISPLAY, ID_FIT,
    ID_ABOUT,
};

static HINSTANCE inst;
static HWND main_wnd, cap_wnd;
static HMENU cam_menu;
static char dev_name[MAX_DEVS][80];
static int dev_count, dev_cur = -1, recording, fit;
static char status[256], folder[MAX_PATH];

/* ------------------------------------------------------------- helpers */

static void set_status(const char *s)
{
    RECT r;
    lstrcpynA(status, s, sizeof(status));
    GetClientRect(main_wnd, &r);
    r.top = r.bottom - STATUS_H;
    InvalidateRect(main_wnd, &r, TRUE);
}

static DWORD reg_get(const char *name, DWORD def)
{
    HKEY k;
    DWORD v = def, n = sizeof(v), type;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, REG_KEY, 0, KEY_READ, &k) == ERROR_SUCCESS) {
        if (RegQueryValueExA(k, name, 0, &type, (BYTE *)&v, &n) != ERROR_SUCCESS || type != REG_DWORD)
            v = def;
        RegCloseKey(k);
    }
    return v;
}

static void reg_put(const char *name, DWORD v)
{
    HKEY k;
    DWORD disp;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, REG_KEY, 0, 0, 0, KEY_WRITE, 0, &k, &disp) == ERROR_SUCCESS) {
        RegSetValueExA(k, name, 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
        RegCloseKey(k);
    }
}

/* My Documents\Camera (created when needed) */
static const char *pictures_folder(void)
{
    HKEY k;
    DWORD n = sizeof(folder), type;
    folder[0] = 0;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Shell Folders",
                      0, KEY_READ, &k) == ERROR_SUCCESS) {
        if (RegQueryValueExA(k, "Personal", 0, &type, (BYTE *)folder, &n) != ERROR_SUCCESS || type != REG_SZ)
            folder[0] = 0;
        RegCloseKey(k);
    }
    if (!folder[0])
        lstrcpyA(folder, "C:\\My Documents");
    CreateDirectoryA(folder, 0);
    lstrcatA(folder, "\\Camera");
    CreateDirectoryA(folder, 0);
    return folder;
}

/* the first free name: PIC0001.BMP, VID0001.AVI, ... */
static void next_name(char *out, const char *prefix, const char *ext)
{
    int i;
    const char *dir = pictures_folder();
    for (i = 1; i < 10000; i++) {
        wsprintfA(out, "%s\\%s%04d.%s", dir, prefix, i, ext);
        if (GetFileAttributesA(out) == 0xFFFFFFFFu)
            return;
    }
}

static const char *base_name(const char *path)
{
    const char *b = path;
    for (; *path; path++)
        if (*path == '\\')
            b = path + 1;
    return b;
}

/* --------------------------------------------------------------- camera */

static void list_devices(void)
{
    char ver[80];
    int i;
    dev_count = 0;
    for (i = 0; i < MAX_DEVS; i++) {
        if (capGetDriverDescriptionA(i, dev_name[i], sizeof(dev_name[i]), ver, sizeof(ver)))
            dev_count = i + 1;
        else
            dev_name[i][0] = 0;
    }
}

static void build_camera_menu(void)
{
    int i, any = 0;
    while (GetMenuItemCount(cam_menu) > 0)
        DeleteMenu(cam_menu, 0, MF_BYPOSITION);
    for (i = 0; i < dev_count; i++) {
        if (!dev_name[i][0])
            continue;
        AppendMenuA(cam_menu, MF_STRING | (i == dev_cur ? MF_CHECKED : 0), ID_DEV0 + i, dev_name[i]);
        any = 1;
    }
    if (!any)
        AppendMenuA(cam_menu, MF_STRING | MF_GRAYED, 0, "(no camera found)");
    AppendMenuA(cam_menu, MF_SEPARATOR, 0, 0);
    AppendMenuA(cam_menu, MF_STRING, ID_REFRESH, "&Look for cameras again");
    DrawMenuBar(main_wnd);
}

/* the window around the picture: video size + status line */
static void fit_window(void)
{
    CAPSTATUS cs;
    RECT r;
    int w = 320, h = 240;
    memset(&cs, 0, sizeof(cs));
    if (dev_cur >= 0 && capGetStatus(cap_wnd, &cs, sizeof(cs)) && cs.uiImageWidth && cs.uiImageHeight) {
        w = (int)cs.uiImageWidth;
        h = (int)cs.uiImageHeight;
    }
    if (fit)
        return;                         /* the picture follows the window */
    SetWindowPos(cap_wnd, 0, 0, 0, w, h, SWP_NOZORDER | SWP_NOMOVE);
    r.left = r.top = 0;
    r.right = w < 240 ? 240 : w;
    r.bottom = h + STATUS_H;
    AdjustWindowRect(&r, GetWindowLongA(main_wnd, GWL_STYLE), TRUE);
    SetWindowPos(main_wnd, 0, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOMOVE);
}

static void layout(void)
{
    RECT r;
    GetClientRect(main_wnd, &r);
    if (fit) {
        MoveWindow(cap_wnd, 0, 0, r.right, r.bottom - STATUS_H, TRUE);
        capPreviewScale(cap_wnd, TRUE);
    } else
        capPreviewScale(cap_wnd, FALSE);
}

static void update_menus(void)
{
    HMENU m = GetMenu(main_wnd);
    CAPDRIVERCAPS caps;
    int on = dev_cur >= 0;
    memset(&caps, 0, sizeof(caps));
    if (on)
        capDriverGetCaps(cap_wnd, &caps, sizeof(caps));
    EnableMenuItem(m, ID_PICTURE, on && !recording ? MF_ENABLED : MF_GRAYED);
    EnableMenuItem(m, ID_RECORD, on ? MF_ENABLED : MF_GRAYED);
    ModifyMenuA(m, ID_RECORD, MF_BYCOMMAND | MF_STRING, ID_RECORD,
                recording ? "&Stop recording\tR" : "&Record video\tR");
    EnableMenuItem(m, ID_SOURCE, on && caps.fHasDlgVideoSource && !recording ? MF_ENABLED : MF_GRAYED);
    EnableMenuItem(m, ID_FORMAT, on && caps.fHasDlgVideoFormat && !recording ? MF_ENABLED : MF_GRAYED);
    EnableMenuItem(m, ID_DISPLAY, on && caps.fHasDlgVideoDisplay && !recording ? MF_ENABLED : MF_GRAYED);
    CheckMenuItem(m, ID_FIT, fit ? MF_CHECKED : MF_UNCHECKED);
    DrawMenuBar(main_wnd);
}

static void show_size(void)
{
    CAPSTATUS cs;
    char s[200];
    memset(&cs, 0, sizeof(cs));
    capGetStatus(cap_wnd, &cs, sizeof(cs));
    wsprintfA(s, "%s  -  %ux%u", dev_name[dev_cur], cs.uiImageWidth, cs.uiImageHeight);
    set_status(s);
}

static void disconnect(void)
{
    if (dev_cur < 0)
        return;
    capPreview(cap_wnd, FALSE);
    capDriverDisconnect(cap_wnd);
    dev_cur = -1;
}

static int connect_to(int i)
{
    char s[200];
    disconnect();
    if (i < 0 || i >= dev_count || !dev_name[i][0])
        return 0;
    set_status("Opening the camera...");
    UpdateWindow(main_wnd);
    if (!capDriverConnect(cap_wnd, i)) {
        wsprintfA(s, "Could not open \"%s\". Is another program using it?", dev_name[i]);
        set_status(s);
        build_camera_menu();
        update_menus();
        return 0;
    }
    dev_cur = i;
    reg_put("Device", (DWORD)i);
    capPreviewRate(cap_wnd, 66);        /* ~15 pictures a second */
    capPreview(cap_wnd, TRUE);
    layout();
    fit_window();
    show_size();
    build_camera_menu();
    update_menus();
    return 1;
}

/* the driver's own error messages, in the status line */
static LRESULT CALLBACK on_cap_error(HWND w, int id, LPCSTR text)
{
    char s[256];
    if (!id)
        return 1;
    wsprintfA(s, "Camera: %s", text ? text : "error");
    set_status(s);
    return 1;
}

static void take_picture(void)
{
    char path[MAX_PATH], s[MAX_PATH + 40];
    next_name(path, "PIC", "BMP");
    if (capGrabFrameNoStop(cap_wnd) && capFileSaveDIB(cap_wnd, path)) {
        wsprintfA(s, "Picture saved: %s", base_name(path));
        MessageBeep(MB_OK);
    } else
        lstrcpyA(s, "The picture could not be taken.");
    set_status(s);
}

static void toggle_recording(void)
{
    CAPTUREPARMS p;
    char path[MAX_PATH], s[MAX_PATH + 60];
    if (recording) {
        capCaptureStop(cap_wnd);
        return;                         /* capCaptureSequence returns below */
    }
    next_name(path, "VID", "AVI");
    capFileSetCaptureFile(cap_wnd, path);
    memset(&p, 0, sizeof(p));
    capCaptureGetSetup(cap_wnd, &p, sizeof(p));
    p.dwRequestMicroSecPerFrame = 66667;    /* 15 a second */
    p.fMakeUserHitOKToCapture = FALSE;
    p.fYield = TRUE;                        /* keep this window working while recording */
    p.fCaptureAudio = FALSE;
    p.vKeyAbort = 0;
    p.fAbortLeftMouse = FALSE;
    p.fAbortRightMouse = FALSE;
    p.fLimitEnabled = FALSE;
    capCaptureSetSetup(cap_wnd, &p, sizeof(p));
    recording = 1;
    update_menus();
    wsprintfA(s, "Recording %s ...  (press R or Record again to stop)", base_name(path));
    set_status(s);
    if (capCaptureSequence(cap_wnd)) {
        /* with fYield the call returns at once; the end is reported by the status callback */
        return;
    }
    recording = 0;
    update_menus();
    set_status("Recording could not start.");
}

static LRESULT CALLBACK on_cap_status(HWND w, int id, LPCSTR text)
{
    char path[MAX_PATH], s[MAX_PATH + 40];
    if (id == IDS_CAP_END && recording) {
        recording = 0;
        capFileGetCaptureFile(cap_wnd, path, sizeof(path));
        wsprintfA(s, "Video saved: %s", base_name(path));
        set_status(s);
        update_menus();
    }
    return 1;
}

/* --------------------------------------------------------------- window */

static HMENU make_menu(void)
{
    HMENU bar = CreateMenu(), file = CreatePopupMenu(), set = CreatePopupMenu(), help = CreatePopupMenu();
    cam_menu = CreatePopupMenu();
    AppendMenuA(file, MF_STRING, ID_PICTURE, "Take &picture\tSpace");
    AppendMenuA(file, MF_STRING, ID_RECORD, "&Record video\tR");
    AppendMenuA(file, MF_SEPARATOR, 0, 0);
    AppendMenuA(file, MF_STRING, ID_FOLDER, "&Open the Camera folder");
    AppendMenuA(file, MF_SEPARATOR, 0, 0);
    AppendMenuA(file, MF_STRING, ID_EXIT, "E&xit");
    AppendMenuA(set, MF_STRING, ID_SOURCE, "Video &Source...");
    AppendMenuA(set, MF_STRING, ID_FORMAT, "Video &Format (size)...");
    AppendMenuA(set, MF_STRING, ID_DISPLAY, "Video &Display...");
    AppendMenuA(set, MF_SEPARATOR, 0, 0);
    AppendMenuA(set, MF_STRING, ID_FIT, "Fit the picture to the &window");
    AppendMenuA(help, MF_STRING, ID_ABOUT, "&About Camera");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)file, "&File");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)cam_menu, "&Camera");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)set, "&Settings");
    AppendMenuA(bar, MF_POPUP, (UINT_PTR)help, "&Help");
    return bar;
}

static void paint(HWND w)
{
    PAINTSTRUCT ps;
    RECT r, t;
    HDC dc = BeginPaint(w, &ps);
    HFONT old = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    GetClientRect(w, &r);
    t = r;
    t.top = r.bottom - STATUS_H;
    FillRect(dc, &t, GetSysColorBrush(COLOR_BTNFACE));
    DrawEdge(dc, &t, BDR_SUNKENOUTER, BF_RECT);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    t.left += 6;
    DrawTextA(dc, status, -1, &t, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    if (dev_cur < 0) {
        t = r;
        t.bottom -= STATUS_H;
        FillRect(dc, &t, GetStockObject(BLACK_BRUSH));
        SetTextColor(dc, RGB(255, 255, 255));
        InflateRect(&t, -12, -12);
        DrawTextA(dc, dev_count ? "Choose a camera in the Camera menu."
                                : "No camera found.\n\nWindows lists cameras whose driver supports "
                                  "Video for Windows. Install the camera's driver, then use "
                                  "Camera > Look for cameras again.",
                  -1, &t, DT_CENTER | DT_WORDBREAK);
    }
    SelectObject(dc, old);
    EndPaint(w, &ps);
}

static LRESULT CALLBACK wnd_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        cap_wnd = capCreateCaptureWindowA("", WS_CHILD | WS_VISIBLE, 0, 0, 320, 240, w, 1);
        capSetCallbackOnError(cap_wnd, on_cap_error);
        capSetCallbackOnStatus(cap_wnd, on_cap_status);
        return 0;
    case WM_SIZE:
        layout();
        InvalidateRect(w, 0, TRUE);
        return 0;
    case WM_PAINT:
        paint(w);
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_SPACE && dev_cur >= 0 && !recording)
            take_picture();
        else if (wp == 'R' && dev_cur >= 0)
            toggle_recording();
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id >= ID_DEV0 && id < ID_DEV0 + MAX_DEVS) {
            if (!recording)
                connect_to(id - ID_DEV0);
            return 0;
        }
        switch (id) {
        case ID_REFRESH:
            if (recording)
                break;
            disconnect();
            list_devices();
            build_camera_menu();
            if (!connect_to((int)reg_get("Device", 0))) {
                int i;
                for (i = 0; i < dev_count && dev_cur < 0; i++)
                    connect_to(i);
            }
            if (dev_cur < 0)
                set_status(dev_count ? "Choose a camera in the Camera menu." : "No camera found.");
            update_menus();
            InvalidateRect(w, 0, TRUE);
            break;
        case ID_PICTURE:
            if (dev_cur >= 0 && !recording)
                take_picture();
            break;
        case ID_RECORD:
            if (dev_cur >= 0)
                toggle_recording();
            break;
        case ID_FOLDER:
            ShellExecuteA(w, "open", pictures_folder(), 0, 0, SW_SHOWNORMAL);
            break;
        case ID_SOURCE:
            capDlgVideoSource(cap_wnd);
            break;
        case ID_FORMAT:
            capDlgVideoFormat(cap_wnd);
            fit_window();
            layout();
            show_size();
            break;
        case ID_DISPLAY:
            capDlgVideoDisplay(cap_wnd);
            break;
        case ID_FIT:
            fit = !fit;
            reg_put("Fit", (DWORD)fit);
            layout();
            fit_window();
            update_menus();
            break;
        case ID_ABOUT:
            MessageBoxA(w, "Camera 1.0 for Windows 98\n\nShows any Video for Windows camera, takes "
                           "pictures (Space) and records video (R).\nPictures and videos go to "
                           "My Documents\\Camera.\n\nUnofficial. Not made or supported by Sony.",
                        "About Camera", MB_OK | MB_ICONINFORMATION);
            break;
        case ID_EXIT:
            SendMessageA(w, WM_CLOSE, 0, 0);
            break;
        }
        return 0;
    }
    case WM_CLOSE:
        if (recording)
            capCaptureStop(cap_wnd);
        disconnect();
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(w, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hi, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASSA wc;
    MSG m;
    HACCEL acc;
    ACCEL keys[2] = { { FVIRTKEY, VK_SPACE, ID_PICTURE }, { FVIRTKEY, 'R', ID_RECORD } };
    int i;

    inst = hi;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hi;
    wc.hIcon = LoadIconA(hi, MAKEINTRESOURCEA(1));
    wc.hCursor = LoadCursorA(0, (LPCSTR)IDC_ARROW);
    wc.hbrBackground = GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = "WIN98PCCamera";
    RegisterClassA(&wc);
    fit = (int)reg_get("Fit", 0);
    main_wnd = CreateWindowA(wc.lpszClassName, APP_NAME, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                             360, 320, 0, make_menu(), hi, 0);
    lstrcpyA(status, "Looking for cameras...");
    ShowWindow(main_wnd, show);
    UpdateWindow(main_wnd);

    list_devices();
    build_camera_menu();
    if (!connect_to((int)reg_get("Device", 0)))
        for (i = 0; i < dev_count && dev_cur < 0; i++)
            connect_to(i);
    if (dev_cur < 0) {
        set_status(dev_count ? "Choose a camera in the Camera menu." : "No camera found.");
        fit_window();
    }
    update_menus();

    acc = CreateAcceleratorTableA(keys, 2);
    while (GetMessageA(&m, 0, 0, 0) > 0)
        if (!TranslateAcceleratorA(main_wnd, acc, &m)) {
            TranslateMessage(&m);
            DispatchMessageA(&m);
        }
    return (int)m.wParam;
}
