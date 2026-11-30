#include "game.h"
#include <windows.h>
#include <i86.h>
#include "main.h"

EWRAM_DATA int32 fps;
EWRAM_DATA int32 frameIndex = 0;
EWRAM_DATA int32 fpsCounter = 0;
EWRAM_DATA uint32 curSoundBuffer = 0;

const void* TRACKS_AD4;
const void* TITLE_SCR;
const void* levelData;

//LARGE_INTEGER g_timer;
//LARGE_INTEGER g_current;

#define MAX_ARGS 32

HINSTANCE       MyInstance;
static char     GenericClass[32]="GenericClass";

static BOOL FirstInstance( HINSTANCE );
static BOOL AnyInstance( HINSTANCE, int, LPSTR );

long _EXPORT FAR PASCAL WindowProc( HWND, unsigned, UINT, LONG );

HINSTANCE hMMsystem = NULL;
FARPROC fptimeGetTime;
FARPROC fpSoundInit;
FARPROC fpSoundQuit;
FARPROC fpSoundPosition;
FARPROC fpSoundFlag;
FARPROC fpSoundWrite;

HINSTANCE hWinG = NULL;
FARPROC fpWinGCreateDC;
FARPROC fpWinGCreateBitmap;
FARPROC fpWinGGetDIBPointer;
FARPROC fpWinGStretchBlt;
FARPROC fpWinGSetDIBColorTable;

struct {
    BITMAPINFOHEADER bmiHeader;
    RGBQUAD          bmiColors[256];
} bmiBuffer;

HWND globalHWND = NULL;
HDC hdcWinG = NULL;
BITMAPINFO *bmi = (BITMAPINFO *)&bmiBuffer;
HBITMAP backBitmap = 0;
HBITMAP hOldBitmap;
char far *farbitmap;
int WINDOW_WIDTH = 480;
int WINDOW_HEIGHT = 320;

static int sound_flag = 0;
HGLOBAL hSoundMem = NULL;

int ParseWin16CmdLine(HINSTANCE hInstance, LPSTR lpCmdLine, char*** pArgv) {
	int argc = 0;
	char** argv;
	char* p;
	char buf[256];
	int bufIdx;
	int inQuote;

	argv = (char**)calloc(MAX_ARGS, sizeof(char*));
	if (!argv) return 0;

	GetModuleFileName(hInstance, buf, sizeof(buf));
	argv[0] = _strdup(buf);
	argc = 1;

	p = lpCmdLine;
	while (*p != '\0' && argc < MAX_ARGS - 1) {
		while (*p == ' ' || *p == '\t') p++;
        	if (*p == '\0') break;

		bufIdx = 0;
		inQuote = 0;

        	while (*p != '\0') {
			if (*p == '"') {
				inQuote = !inQuote;
			} else if (!inQuote && (*p == ' ' || *p == '\t')) {
				break;
			} else {
				if (bufIdx < sizeof(buf) - 1) {
					buf[bufIdx++] = *p;
				}
			}
			p++;
		}
		buf[bufIdx] = '\0';

		argv[argc++] = _strdup(buf);
	}

	argv[argc] = NULL;
	*pArgv = argv;
	return argc;
}

int Check_Screen_Colors()
{
	HDC hdc;
	int bitsPerPixel;
	int numPlanes;
	int bpp;

	hdc = GetDC(NULL);

	bitsPerPixel = GetDeviceCaps(hdc, BITSPIXEL);
	numPlanes    = GetDeviceCaps(hdc, PLANES);
	bpp = bitsPerPixel * numPlanes;

	ReleaseDC(NULL, hdc);

	if(bpp <= 8)
	{
		return 0;
	}

	return 1;
}

int Load_DLL()
{
	hMMsystem = LoadLibrary("TR.DLL");
	if(hMMsystem< (HINSTANCE)HINSTANCE_ERROR)
	{
		return 0;
	}
	fptimeGetTime = GetProcAddress(hMMsystem, "GetTime");
	fpSoundInit = GetProcAddress(hMMsystem, "SoundInit");
	fpSoundQuit = GetProcAddress(hMMsystem, "SoundQuit");
	fpSoundPosition = GetProcAddress(hMMsystem, "SoundPosition");
	fpSoundFlag = GetProcAddress(hMMsystem, "SoundFlag");
	fpSoundWrite = GetProcAddress(hMMsystem, "SoundWrite");
	if ((!fptimeGetTime))
	{
		MessageBox(NULL, "Can't find OpenLara 16bit functions", "Error", MB_OK);
		return 0;
	}

	hWinG = LoadLibrary("WING.DLL");
	if(hWinG< (HINSTANCE)HINSTANCE_ERROR)
	{
		return 0;
	}
	fpWinGCreateDC = GetProcAddress(hWinG, "WinGCreateDC");
	fpWinGCreateBitmap = GetProcAddress(hWinG, "WinGCreateBitmap");
	fpWinGGetDIBPointer = GetProcAddress(hWinG, "WinGGetDIBPointer");
	fpWinGStretchBlt = GetProcAddress(hWinG, "WinGStretchBlt");
	fpWinGSetDIBColorTable = GetProcAddress(hWinG, "WinGSetDIBColorTable");
	if (	(!fpWinGSetDIBColorTable) ||
		(!fpWinGCreateBitmap) ||
		(!fpWinGGetDIBPointer) ||
		(!fpWinGStretchBlt) ||
		(!fpWinGSetDIBColorTable) )
	{
		MessageBox(NULL, "Can't find WinG functions", "Error", MB_OK);
		return 0;
	}

	return 1;
}


void init_Wing_Bitmap()
{
	DWORD ptr;

	memset(&bmiBuffer, 0, sizeof(bmiBuffer));
	bmi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	bmi->bmiHeader.biWidth = FRAME_WIDTH;
	bmi->bmiHeader.biHeight = -(FRAME_HEIGHT);
	bmi->bmiHeader.biPlanes = 1;
	bmi->bmiHeader.biBitCount = 8;
	bmi->bmiHeader.biCompression = BI_RGB;
	bmi->bmiHeader.biClrUsed = 256;

	hdcWinG = (HDC)_Call16(fpWinGCreateDC, "");
	backBitmap = (HBITMAP)_Call16(fpWinGCreateBitmap, "wpp", hdcWinG, bmi, &farbitmap);
	hOldBitmap = SelectObject(hdcWinG, backBitmap);

	ptr = _Call16(fpWinGGetDIBPointer, "wp", backBitmap, bmi);
	farbitmap = (char __far *)MK_FP( ptr >> 16, ptr & 0xffff );

	_fmemset(farbitmap, 0, FRAME_WIDTH * FRAME_HEIGHT);
}

static const uint32 rgb_table[32] =
{0, 8, 16, 25, 33, 41, 49, 58, 66, 74, 82, 90, 99, 107, 115, 123, 132, 140, 148, 156, 165, 173, 181, 189, 197, 206, 214, 222, 230, 239, 247, 255};

void osSetPalette(const uint16* palette)
{
	uint16 i, c;
	RGBQUAD *willPalette;
	willPalette = &(bmi->bmiColors[0]);

	for(i = 0; i < 256; i++)
	{
		c = palette[i];
		willPalette[i].rgbRed   = rgb_table[c & 31];
		willPalette[i].rgbGreen = rgb_table[(c >> 5) & 31];
		willPalette[i].rgbBlue  = rgb_table[(c >> 10) & 31];
		willPalette[i].rgbReserved = 0;
	}

	_Call16(fpWinGSetDIBColorTable, "wwwp", hdcWinG, 0, 256, willPalette);
}

int32 osGetSystemTimeMS()
{
	return _Call16(fptimeGetTime, "");
}

bool osSaveSettings()
{
	FILE* f = fopen("settings.dat", "wb");
	if (!f) return false;
	fwrite(&gSettings, sizeof(gSettings), 1, f);
	fclose(f);
	return true;
}

bool osLoadSettings()
{
	FILE* f = fopen("settings.dat", "rb");
	if (!f) return false;
	uint8 version;
	fread(&version, 1, 1, f);
	if (version != gSettings.version) {
		fclose(f);
		return false;
	}
	fread((uint8*)&gSettings + 1, sizeof(gSettings) - 1, 1, f);
	fclose(f);
	return true;
}

bool osCheckSave()
{
	FILE* f = fopen("savegame.dat", "rb");
	if (!f) return false;
	fclose(f);
	return true;
}

bool osSaveGame()
{
	FILE* f = fopen("savegame.dat", "wb");
	if (!f) return false;
	fwrite(&gSaveGame, sizeof(gSaveGame), 1, f);
	fwrite(&gSaveData, gSaveGame.dataSize, 1, f);
	fclose(f);
	return true;
}

bool osLoadGame()
{
	FILE* f = fopen("savegame.dat", "rb");
	if (!f) return false;

	uint32 version;
	fread(&version, sizeof(version), 1, f);

	if (SAVEGAME_VER != version)
	{
		fclose(f);
		return false;
	}

	fread(&gSaveGame.dataSize, sizeof(gSaveGame) - sizeof(version), 1, f);
	fread(&gSaveData, gSaveGame.dataSize, 1, f);
	fclose(f);
	return true;
}

void osJoyVibrate(int32 index, int32 L, int32 R) {}

int8 soundBuffer[SND_SAMPLES];

void soundInit()
{
	sndInit();
	memset(soundBuffer, 0x80, sizeof(soundBuffer));

	hSoundMem = GlobalAlloc(GMEM_FIXED, SND_SAMPLES);
	if(hSoundMem == NULL)
	{
		return;
	}

	int i = _Call16(fpSoundInit, "w", SND_SAMPLES);
	if(i == 0)
	{
		return;
	}

	sound_flag = 1;
}

void soundFill()
{
	sndFill(soundBuffer);

	/*DWORD far16_ptr;
	char *flat_ptr;
	far16_ptr = (DWORD)hSoundMem;
	flat_ptr = (char *)MK_FP32((void __far16 *)far16_ptr);
	memcpy(flat_ptr, soundBuffer, SND_SAMPLES);
	_Call16(fpSoundWrite, "p", flat_ptr);*/
	_Call16(fpSoundWrite, "p", soundBuffer);
}

void blit()
{
	HDC hdcWin;
	char *pix;
	pix = (char *)&fb[0];

	_fmemcpy(farbitmap, pix, FRAME_WIDTH * FRAME_HEIGHT);

	hdcWin = GetDC(globalHWND);
	_Call16(fpWinGStretchBlt, "wwwwwwwwww", hdcWin, 0, 0, WINDOW_WIDTH, WINDOW_HEIGHT, hdcWinG, 0, 0, FRAME_WIDTH, FRAME_HEIGHT);
	ReleaseDC(globalHWND, hdcWin);
}

LONG _EXPORT FAR PASCAL WindowProc( HWND hwnd, unsigned msg,
                                     UINT wparam, LONG lparam )
{
	switch (msg)
	{
		case WM_ACTIVATE:
		{
			keys = 0;
			break;
		}

		case WM_DESTROY :
		{
			PostQuitMessage(0);
			break;
		}

		case WM_SIZE:
		{
			WINDOW_WIDTH = lparam & 0xffff;
			WINDOW_HEIGHT = (lparam & 0xffff0000) >> 16;
			break;
		}

		case WM_KEYDOWN    :
		case WM_KEYUP      :
		case WM_SYSKEYUP   :
		case WM_SYSKEYDOWN :
		{
			InputKey key = IK_NONE;
			switch (wparam) {
				case VK_UP     : key = IK_UP;     break;
				case VK_RIGHT  : key = IK_RIGHT;  break;
				case VK_DOWN   : key = IK_DOWN;   break;
				case VK_LEFT   : key = IK_LEFT;   break;
				case VK_CONTROL: key = IK_A;      break;
				case 'X'       : key = IK_B;      break;
				case VK_SPACE  : key = IK_Y;      break;
				case VK_MENU   : key = IK_X;      break;
				case 'Z'       : key = IK_L;      break;
				case VK_SHIFT  : key = IK_R;      break;
				case VK_ESCAPE : key = IK_SELECT; break;
			}

			if (wparam == '1') players[0]->extraL->goalWeapon = WEAPON_PISTOLS;
			if (wparam == '2') players[0]->extraL->goalWeapon = WEAPON_MAGNUMS;
			if (wparam == '3') players[0]->extraL->goalWeapon = WEAPON_UZIS;
			if (wparam == '4') players[0]->extraL->goalWeapon = WEAPON_SHOTGUN;

			if (msg != WM_KEYUP && msg != WM_SYSKEYUP) {
				keys |= key;
			} else {
			keys &= ~key;
			}
			break;
		}

		default :
			return DefWindowProc(hwnd, msg, wparam, lparam);
	}

	return 0;
}

const void* osLoadScreen(LevelID id)
{
	return TITLE_SCR;
}

const void* osLoadLevel(LevelID id)
{
	// level1
	char buf[32];

	delete[] levelData;

	sprintf(buf, "data/%s.PKD", (const char*)gLevelInfo[id].data);

	FILE *f = fopen(buf, "rb");

	if (!f)
		return NULL;

	{
		fseek(f, 0, SEEK_END);
		int32 size = ftell(f);
		fseek(f, 0, SEEK_SET);
		uint8* data = new uint8[size];
		fread(data, 1, size, f);
		fclose(f);

		levelData = data;
	}

// tracks
	if (!TRACKS_AD4)
	{
		FILE *f = fopen("data/TRACKS.AD4", "rb");
		if (!f)
			return NULL;

		fseek(f, 0, SEEK_END);
		int32 size = ftell(f);
		fseek(f, 0, SEEK_SET);
		uint8* data = new uint8[size];
		fread(data, 1, size, f);
		fclose(f);

		TRACKS_AD4 = data;
	}

	if (!TITLE_SCR)
	{
		FILE *f = fopen("data/TITLE.SCR", "rb");
		if (!f)
			return NULL;

		fseek(f, 0, SEEK_END);
		int32 size = ftell(f);
		fseek(f, 0, SEEK_SET);
		uint8* data = new uint8[size];
		fread(data, 1, size, f);
		fclose(f);

		TITLE_SCR = data;
	}

	return (void*)levelData;
}


void OS_Quit(void)
{
	if(hdcWinG)
	{
		SelectObject(hdcWinG, hOldBitmap);
		DeleteDC(hdcWinG);
		DeleteObject(backBitmap);
	}

	if(sound_flag)
	{
		_Call16(fpSoundQuit, "");
	}

	if(hWinG >= (HINSTANCE)HINSTANCE_ERROR)
	{
		FreeLibrary(hWinG);
	}
	if(hMMsystem >= (HINSTANCE)HINSTANCE_ERROR)
	{
		FreeLibrary(hMMsystem);
	}

	if(MyInstance)
	{
		UnregisterClass(GenericClass, MyInstance);
	}
}


/*
 * WinMain - initialization, message loop
 */
int PASCAL WinMain( HINSTANCE this_inst, HINSTANCE prev_inst, LPSTR cmdline,
                    int cmdshow )
{
	int argc;
	char** argv;
	MyInstance = this_inst;

	if(!Check_Screen_Colors())
	{
		MessageBox(NULL, "OpenLara for Windows 3.1 requires higher than 15 bit colors mode.", "Error", MB_OK);
		return( FALSE );
	}

	if(!Load_DLL())
	{
		return( FALSE );
	}
	init_Wing_Bitmap();

	freopen("NUL", "w", stdout);

	atexit(OS_Quit);

#ifdef __WINDOWS_386__
	sprintf( GenericClass, "GenericClass%d", this_inst );
	prev_inst = 0;
#endif
	if( !prev_inst )
	{
		if( !FirstInstance( this_inst ) )
		{
			return( FALSE );
		}
	}
	if( !AnyInstance( this_inst, cmdshow, cmdline ) )
	{
		return( FALSE );
	}

	argc = ParseWin16CmdLine(MyInstance, cmdline, &argv);

	soundInit();

	gameInit();

	MSG msg;

	int32 startTime = osGetSystemTimeMS() - 33;
 	int32 lastFrame = 0;

	do {
		if(sound_flag)
		{
			if(_Call16(fpSoundFlag, ""))
			{
				soundFill();
			}
		}

		if (PeekMessage(&msg, 0, 0, 0, PM_REMOVE)) {
			TranslateMessage(&msg);
			DispatchMessage(&msg);
		} else {
			int32 msTime = osGetSystemTimeMS();
			int32 frame = (msTime - startTime) / 33;

			int32 count = frame - lastFrame;
			gameUpdate(count);
			lastFrame = frame;

			gameRender();

			blit();

			fpsCounter++;
			if( ((msTime - frameIndex) / 33) >= 30)
			{
				if(fpsCounter >= 30) fpsCounter = 30;
				fps = fpsCounter;
				frameIndex = msTime;
				fpsCounter = 0;
			}
		}
	} while (msg.message != WM_QUIT);

    return 0;
}


/*
 * FirstInstance - register window class for the application,
 *                 and do any other application initialization
 */
static BOOL FirstInstance( HINSTANCE this_inst )
{
	WNDCLASS    wc;
	BOOL        rc;

	/*
	 * set up and register window class
	 */
	wc.style = CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc = (WNDPROC) WindowProc;
	wc.cbClsExtra = 0;
	wc.cbWndExtra = sizeof( DWORD );
	wc.hInstance = this_inst;
	wc.hIcon = LoadIcon( this_inst, "LaraIcon" );
	wc.hCursor = LoadCursor( NULL, IDC_ARROW );
	wc.hbrBackground = GetStockObject( WHITE_BRUSH );
	wc.lpszMenuName = NULL;
	wc.lpszClassName = GenericClass;
	rc = RegisterClass( &wc );
	return( rc );

} /* FirstInstance */

/*
 * AnyInstance - do work required for every instance of the application:
 *                create the window, initialize data
 */
static BOOL AnyInstance( HINSTANCE this_inst, int cmdshow, LPSTR cmdline )
{
	HWND        hwnd;
	extra_data  *edata_ptr;

	/*
	 * create main window
	 */
	hwnd = CreateWindow(
		GenericClass,           /* class */
		"OpenLara for Windows 3.1",  /* caption */
		WS_OVERLAPPEDWINDOW,    /* style */
		CW_USEDEFAULT,          /* init. x pos */
		CW_USEDEFAULT,          /* init. y pos */
		480,                    /* init. x size */
		320,                    /* init. y size */
		NULL,                   /* parent window */
		NULL,                   /* menu handle */
		this_inst,              /* program handle */
		NULL                    /* create parms */
		);

	if( !hwnd ) return( FALSE );

	/*
	 * set up data associated with this window
	 */
	edata_ptr = (extra_data *)malloc( sizeof( extra_data ) );
	if( edata_ptr == NULL ) return( FALSE );
	edata_ptr->cmdline = cmdline;
	SetWindowLong( hwnd, EXTRA_DATA_OFFSET, (DWORD) edata_ptr );

	/*
	 * display window
	 */
	ShowWindow( hwnd, cmdshow );
	UpdateWindow( hwnd );

	globalHWND = hwnd;

	return( TRUE );

} /* AnyInstance */

/*
 * AboutDlgProc - processes messages for the about dialog.
 */
BOOL _EXPORT FAR PASCAL AboutDlgProc( HWND hwnd, unsigned msg,
                                UINT wparam, LONG lparam )
{
	lparam = lparam;                    /* turn off warning */

	switch( msg ) {
		case WM_INITDIALOG:
			return( TRUE );

		case WM_COMMAND:
			if( LOWORD( wparam ) == IDOK ) {
			EndDialog( hwnd, TRUE );
			return( TRUE );
        		}
        		break;
    	}
	return( FALSE );

} /* AboutDlgProc */