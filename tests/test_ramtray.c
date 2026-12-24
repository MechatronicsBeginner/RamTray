/* Tests for ramtray.c. Build and run with:  .\build.ps1 -Test
 *
 * The pinning and autostart code writes to HKEY_CURRENT_USER, so the tests first
 * redirect that whole hive to a scratch key (this process only). Your real tray
 * and startup settings are never touched; if the redirect fails, nothing runs.
 */
#define RAMTRAY_TEST
#include "../ramtray.c"

#define SCRATCH L"Software\\RamTrayTest"
static int ok, bad;
#define CHECK(c) do { if (c) ok++; else { bad++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void set_string(const WCHAR *key, const WCHAR *name, const WCHAR *v)
{
    RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_SZ, v, (DWORD)((wcslen(v) + 1) * sizeof(WCHAR)));
}

static DWORD promoted(const WCHAR *key)
{
    DWORD v = 99, cb = sizeof v;
    RegGetValueW(HKEY_CURRENT_USER, key, L"IsPromoted", RRF_RT_REG_DWORD, NULL, &v, &cb);
    return v;
}

static void test_logic(void)
{
    CHECK(percent(0, 100) == 0);
    CHECK(percent(494, 1000) == 49);
    CHECK(percent(495, 1000) == 50);
    CHECK(percent(64ULL << 30, 64ULL << 30) == 100);
    CHECK(percent(1, 0) == 0);
    CHECK(pick_color(WARN_PCT - 1, FALSE) == RGB(255, 255, 255));
    CHECK(pick_color(WARN_PCT, FALSE) != pick_color(WARN_PCT - 1, FALSE));
    CHECK(pick_color(CRIT_PCT, FALSE) != pick_color(CRIT_PCT - 1, FALSE));

    const WCHAR *exe = L"C:\\Apps\\RamTray\\RamTray.exe";
    CHECK(same_exe(L"c:\\apps\\ramtray\\ramtray.exe", exe));
    CHECK(same_exe(L"{6D809377-6AF0-444B-8957-A3773F02200E}\\RamTray\\RamTray.exe", exe));
    CHECK(!same_exe(L"D:\\Other\\RamTray.exe", exe));
    CHECK(!same_exe(L"{6D809377-6AF0-444B-8957-A3773F02200E}\\Other\\Other.exe", exe));
    CHECK(!same_exe(L"{X}\\", exe));
    CHECK(!same_exe(L"", exe));
}

static void test_registry(void)
{
    DWORD zero = 0;
    wcscpy(g_exe, L"C:\\Apps\\RamTray\\RamTray.exe");
    CHECK(!already_pinned_once());
    CHECK(!try_pin());                                    /* Windows has no entry yet */
    set_string(NOTIFY_KEY L"\\111", L"ExecutablePath", g_exe);
    set_string(NOTIFY_KEY L"\\222", L"ExecutablePath", L"C:\\Other\\Other.exe");
    RegSetKeyValueW(HKEY_CURRENT_USER, NOTIFY_KEY L"\\222", L"IsPromoted", REG_DWORD, &zero, sizeof zero);
    CHECK(try_pin());
    CHECK(already_pinned_once());
    CHECK(promoted(NOTIFY_KEY L"\\111") == 1);
    CHECK(promoted(NOTIFY_KEY L"\\222") == 0);            /* other apps are left alone */

    CHECK(!autostart_on());
    toggle_autostart();
    CHECK(autostart_on());
    BYTE off[12] = {3};                                   /* as if disabled in Task Manager */
    RegSetKeyValueW(HKEY_CURRENT_USER, APPROVED_KEY, APP, REG_BINARY, off, sizeof off);
    CHECK(!autostart_on());
    toggle_autostart();
    CHECK(autostart_on());
    toggle_autostart();
    CHECK(!autostart_on());
}

/* Windows allows 10,000 GDI handles per process, so one leak per redraw fails here. */
static void test_redraw_leaks(void)
{
    DestroyIcon(make_icon(50, 16, 0));
    DWORD gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    DWORD user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    int drawn = 0;
    for (; drawn < 12000; drawn++) {
        HICON icon = make_icon(drawn % 101, drawn % 2 ? 16 : 32, RGB(255, 255, 255));
        if (!icon) break;
        DestroyIcon(icon);
    }
    CHECK(drawn == 12000);
    CHECK(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) <= gdi + 5);
    CHECK(GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS) <= user + 5);
}

int wmain(void)
{
    HKEY scratch, probe;
    RegDeleteTreeW(HKEY_CURRENT_USER, SCRATCH);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, SCRATCH, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &scratch, NULL) ||
        RegOverridePredefKey(HKEY_CURRENT_USER, scratch) ||
        !RegOpenKeyExW(HKEY_CURRENT_USER, L"Software", 0, KEY_READ, &probe)) {   /* must look empty */
        printf("Could not isolate the registry; no tests were run.\n");
        return 2;
    }
    test_logic();
    test_registry();
    test_redraw_leaks();
    RegOverridePredefKey(HKEY_CURRENT_USER, NULL);
    RegCloseKey(scratch);
    RegDeleteTreeW(HKEY_CURRENT_USER, SCRATCH);
    printf("%d passed, %d failed\n", ok, bad);
    return bad ? 1 : 0;
}
