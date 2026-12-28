/* gen_streamzetje - geeft vastgelopen internetstreams in Winamp een zetje.
 *
 * Kijkt elke halve seconde naar Winamp:
 *  - speelt er een livestream (http/https zonder tijdsduur), maar loopt de
 *    teller niet: stop en opnieuw starten;
 *  - meldt Winamp het einde van een livestream (verbinding weg): dezelfde
 *    stream opnieuw starten in plaats van naar de volgende te gaan.
 * Bij stop, pauze of een andere zender doet de plugin niets.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define WM_WA_IPC           WM_USER
#define WM_WA_MPEG_EOF      (WM_USER + 2)
#define IPC_STARTPLAY       102
#define IPC_ISPLAYING       104
#define IPC_GETOUTPUTTIME   105
#define IPC_GETLISTPOS      125
#define IPC_GETPLAYLISTFILE 211
#define IPC_GETINIDIRECTORY 335
#define WINAMP_STOP         40047

#define VERSIE  "1.0"
#define SECTIE  "Streamzetje"
#define TICK_MS 500

typedef struct {
    int version;
    char *description;
    int (*init)(void);
    void (*config)(void);
    void (*quit)(void);
    HWND hwndParent;
    HINSTANCE hDllInstance;
} winampGeneralPurposePlugin;

static int  init(void);
static void config(void);
static void quit(void);

static winampGeneralPurposePlugin plugin = {
    0x10, "Streamzetje " VERSIE " - herstart vastgelopen streams",
    init, config, quit, 0, 0
};

/* instellingen (seconden) */
static int cfgAan = 1, cfgStart = 8, cfgStil = 10, cfgPogingen = 5, cfgLog = 1, cfgHttps = 4;
static char iniPad[MAX_PATH], logPad[MAX_PATH];
static DWORD iniGelezen;

/* toestand */
static WNDPROC  oudeProc;
static BOOL     uni;
static BOOL     httpsGehad;    /* er is deze sessie al een https-stream gestart */
static UINT_PTR timer;
static char  url[1024];        /* stream die we volgen, leeg = geen */
static int   lijstPos;
static int   laatsteTijd;      /* laatst gezien tellerstand in ms */
static DWORD laatsteBeweging;  /* wanneer de teller voor het laatst liep */
static DWORD loopSinds;        /* teller loopt zonder onderbreking sinds; 0 = nee */
static BOOL  heeftGespeeld;    /* deze stream heeft al eens geluid gegeven */
static BOOL  opgegeven;
static int   pogingen;
static int   aantalZetjes;
static BOOL  herstartGepland;
static DWORD herstartOp, laatsteStart;

static LRESULT ipc(WPARAM w, LPARAM l) { return SendMessageA(plugin.hwndParent, WM_WA_IPC, w, l); }

static void logregel(const char *tekst)
{
    SYSTEMTIME t; HANDLE h; DWORD n; char buf[1300]; int len;
    if (!cfgLog) return;
    h = CreateFileA(logPad, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    if (GetFileSize(h, NULL) > 256 * 1024) SetEndOfFile(h);   /* klein houden */
    SetFilePointer(h, 0, NULL, FILE_END);
    GetLocalTime(&t);
    len = _snprintf(buf, sizeof buf - 1, "%04d-%02d-%02d %02d:%02d:%02d  %s\r\n",
                    t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, tekst);
    if (len < 0) len = sizeof buf - 1;
    WriteFile(h, buf, len, &n, NULL);
    CloseHandle(h);
}

static int leesGetal(const char *naam, int standaard, int min, int max)
{
    int v = GetPrivateProfileIntA(SECTIE, naam, standaard, iniPad);
    return v < min ? min : v > max ? max : v;
}

static void leesInstellingen(void)
{
    cfgAan      = leesGetal("Aan", 1, 0, 1);
    cfgStart    = leesGetal("WachtBijStart", 8, 3, 300);
    cfgHttps    = leesGetal("WachtEersteHttps", 4, 2, 300);
    cfgStil     = leesGetal("WachtBijStilte", 10, 3, 300);
    cfgPogingen = leesGetal("MaxPogingenNooitGespeeld", 5, 1, 1000);
    cfgLog      = leesGetal("Logboek", 1, 0, 1);
    iniGelezen  = GetTickCount();
}

static void maakIni(void)
{
    static const char inhoud[] =
        "; Instellingen van Streamzetje. Opslaan is genoeg, Winamp hoeft niet opnieuw te starten.\r\n"
        "[" SECTIE "]\r\n"
        "; 1 = aan, 0 = uit\r\nAan=1\r\n"
        "; seconden geduld bij [Connecting to host]\r\nWachtBijStart=8\r\n"
        "; idem, voor de eerste https-stream na het starten van Winamp (die blijft in 5.9.1 vaak hangen)\r\nWachtEersteHttps=4\r\n"
        "; seconden dat de teller stil mag staan tijdens het spelen\r\nWachtBijStilte=10\r\n"
        "; zoveel keer proberen bij een zender die nog niet heeft gespeeld\r\nMaxPogingenNooitGespeeld=5\r\n"
        "; 1 = bijhouden in gen_streamzetje.log, 0 = niet\r\nLogboek=1\r\n";
    DWORD n;
    HANDLE h = CreateFileA(iniPad, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    WriteFile(h, inhoud, sizeof inhoud - 1, &n, NULL);
    CloseHandle(h);
}

/* Huidige nummer als het een livestream is, anders NULL. */
static const char *huidigeStream(int *pos)
{
    const char *f;
    *pos = (int)ipc(0, IPC_GETLISTPOS);
    f = (const char *)ipc(*pos, IPC_GETPLAYLISTFILE);
    if (!f || (_strnicmp(f, "http://", 7) && _strnicmp(f, "https://", 8))) return NULL;
    if ((int)ipc(1, IPC_GETOUTPUTTIME) > 0) return NULL;      /* heeft een duur: podcast of bestand */
    return f;
}

static void vergeet(void) { url[0] = 0; herstartGepland = FALSE; }

static void volg(const char *f, int pos, DWORD nu)
{
    lstrcpynA(url, f, sizeof url);
    lijstPos = pos;
    laatsteTijd = -1;
    laatsteBeweging = laatsteStart = nu;
    loopSinds = 0;
    heeftGespeeld = opgegeven = herstartGepland = FALSE;
    pogingen = 0;
}

static BOOL zelfde(const char *f, int pos) { return url[0] && pos == lijstPos && !strncmp(url, f, sizeof url - 1); }

/* Extra wachttijd, zodat een zender die plat ligt niet bestookt wordt. */
static int rust(void)
{
    static const int s[] = { 0, 0, 0, 5, 15, 30, 60 };
    return s[pogingen < 6 ? pogingen : 6];
}

static BOOL magNog(void)
{
    if (heeftGespeeld || pogingen < cfgPogingen) return TRUE;
    if (!opgegeven) { opgegeven = TRUE; logregel("Opgegeven: deze zender start niet."); }
    return FALSE;
}

static void herstart(void)
{
    char m[1200];
    pogingen++; aantalZetjes++;
    _snprintf(m, sizeof m - 1, "Zetje (poging %d): %s", pogingen, url); m[sizeof m - 1] = 0;
    logregel(m);
    herstartGepland = FALSE;
    if (!_strnicmp(url, "https://", 8)) httpsGehad = TRUE;
    SendMessageA(plugin.hwndParent, WM_COMMAND, WINAMP_STOP, 0);
    ipc(0, IPC_STARTPLAY);
    laatsteTijd = -1;
    loopSinds = 0;
    laatsteBeweging = laatsteStart = GetTickCount();
}

static VOID CALLBACK tik(HWND h, UINT m, UINT_PTR id, DWORD t)
{
    static BOOL bezig;
    DWORD nu = GetTickCount();
    const char *f; int pos, tijd, grens;
    (void)h; (void)m; (void)id; (void)t;
    if (bezig) return;
    bezig = TRUE;

    if (nu - iniGelezen > 5000) leesInstellingen();
    if (!cfgAan) { vergeet(); goto klaar; }

    switch ((int)ipc(0, IPC_ISPLAYING)) {
    case 1: break;
    case 3: laatsteBeweging = nu; loopSinds = 0; herstartGepland = FALSE; goto klaar;   /* pauze */
    default: vergeet(); goto klaar;                                                       /* stop */
    }

    f = huidigeStream(&pos);
    if (!f) { vergeet(); goto klaar; }
    if (!zelfde(f, pos)) { volg(f, pos, nu); goto klaar; }

    if (herstartGepland) {
        if ((LONG)(nu - herstartOp) >= 0) herstart();
        goto klaar;
    }

    tijd = (int)ipc(0, IPC_GETOUTPUTTIME);
    if (tijd != laatsteTijd) {
        if (laatsteTijd >= 0 && tijd > laatsteTijd) {
            laatsteBeweging = nu;
            if (!loopSinds) loopSinds = nu ? nu : 1;
            if (nu - loopSinds >= 3000) {
                heeftGespeeld = TRUE;
                if (!_strnicmp(url, "https://", 8)) httpsGehad = TRUE;
            }
            if (nu - loopSinds >= 30000 && pogingen) { pogingen = 0; logregel("Stream speelt weer goed."); }
            opgegeven = FALSE;
        }
        laatsteTijd = tijd;
        goto klaar;
    }
    grens = loopSinds ? cfgStil : cfgStart;
    if (!loopSinds && !httpsGehad && !pogingen && !_strnicmp(url, "https://", 8)) grens = cfgHttps;
    grens += rust();
    if (nu - laatsteBeweging >= (DWORD)grens * 1000 && magNog()) {
        logregel(loopSinds ? "Teller staat stil." : "Verbinden duurt te lang.");
        herstart();
    }
klaar:
    bezig = FALSE;
}

/* Verbinding weg. TRUE = wij starten opnieuw, Winamp hoeft niets te doen. */
static BOOL bijEinde(void)
{
    DWORD nu = GetTickCount();
    const char *f; int pos;
    if (!cfgAan || (int)ipc(0, IPC_ISPLAYING) != 1) return FALSE;
    f = huidigeStream(&pos);
    if (!f) return FALSE;
    if (!zelfde(f, pos)) volg(f, pos, nu);
    if (herstartGepland) return TRUE;
    if (!magNog()) return FALSE;
    logregel("Verbinding verbroken.");
    herstartGepland = TRUE;
    herstartOp = nu + 2000 + rust() * 1000;
    return TRUE;
}

static LRESULT CALLBACK nieuweProc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_WA_MPEG_EOF && bijEinde()) return 0;
    return uni ? CallWindowProcW(oudeProc, h, m, w, l) : CallWindowProcA(oudeProc, h, m, w, l);
}

static int init(void)
{
    const char *dir = (const char *)ipc(0, IPC_GETINIDIRECTORY);
    if ((INT_PTR)dir > 65536) {
        _snprintf(iniPad, MAX_PATH - 1, "%s\\Plugins", dir);
        CreateDirectoryA(iniPad, NULL);
        _snprintf(iniPad, MAX_PATH - 1, "%s\\Plugins\\gen_streamzetje.ini", dir);
        _snprintf(logPad, MAX_PATH - 1, "%s\\Plugins\\gen_streamzetje.log", dir);
    } else {
        char *p;
        GetModuleFileNameA(plugin.hDllInstance, iniPad, MAX_PATH - 1);
        if ((p = strrchr(iniPad, '.')) != NULL) *p = 0;
        lstrcpyA(logPad, iniPad);
        lstrcatA(iniPad, ".ini"); lstrcatA(logPad, ".log");
    }
    maakIni();
    leesInstellingen();
    uni = IsWindowUnicode(plugin.hwndParent);
    oudeProc = (WNDPROC)(uni ? SetWindowLongPtrW(plugin.hwndParent, GWLP_WNDPROC, (LONG_PTR)nieuweProc)
                             : SetWindowLongPtrA(plugin.hwndParent, GWLP_WNDPROC, (LONG_PTR)nieuweProc));
    timer = SetTimer(NULL, 0, TICK_MS, tik);
    logregel("Streamzetje " VERSIE " gestart.");
    return 0;
}

static void config(void)
{
    char m[900], cmd[MAX_PATH + 20];
    _snprintf(m, sizeof m - 1,
        "Streamzetje " VERSIE " staat %s.\n\nZetjes sinds de start van Winamp: %d\n"
        "Geduld bij verbinden: %d seconden\nGeduld bij stilvallen: %d seconden\n\n"
        "Logboek:\n%s\n\nInstellingen openen in Kladblok?",
        cfgAan ? "aan" : "uit", aantalZetjes, cfgStart, cfgStil, logPad);
    m[sizeof m - 1] = 0;
    if (MessageBoxA(plugin.hwndParent, m, "Streamzetje", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
        _snprintf(cmd, sizeof cmd - 1, "notepad.exe \"%s\"", iniPad); cmd[sizeof cmd - 1] = 0;
        WinExec(cmd, SW_SHOWNORMAL);
    }
}

static void quit(void)
{
    if (timer) KillTimer(NULL, timer);
    /* Alleen terugzetten als geen andere plugin er na ons tussen is gekomen. */
    if (uni) {
        if ((WNDPROC)GetWindowLongPtrW(plugin.hwndParent, GWLP_WNDPROC) == nieuweProc)
            SetWindowLongPtrW(plugin.hwndParent, GWLP_WNDPROC, (LONG_PTR)oudeProc);
    } else if ((WNDPROC)GetWindowLongPtrA(plugin.hwndParent, GWLP_WNDPROC) == nieuweProc)
        SetWindowLongPtrA(plugin.hwndParent, GWLP_WNDPROC, (LONG_PTR)oudeProc);
    cfgAan = 0;
}

__declspec(dllexport) winampGeneralPurposePlugin *winampGetGeneralPurposePlugin(void) { return &plugin; }
