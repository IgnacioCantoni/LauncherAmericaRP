// fisica_fps.asi (AMERICA RP)
// Cuentas del GTA SA 1.0 US que se hacen una vez por cuadro sin mirar cuánto duró: con FPS altos fallan. Se llevan a lo
// que dan a 30 FPS. Cada parche se pone solo si los bytes son los esperados; con otra versión no toca nada.
//  - Trepar: el último ajuste es distancia / tiempo del cuadro, sin tope. Hacia abajo a más de 0,6 cuenta como caída mortal.
//  - Atascado: el detector mide metros por cuadro. Con muchos FPS se dispara de más y empuja al personaje.
//  - Bordes: el roce le saca al personaje todo lo que resbala en cada cuadro. Con muchos FPS queda colgado del filo de un
//    paredón, en pose de caída, durante segundos. En el aire se le deja un poco de velocidad para que se suelte.
//  - Escalones: el piso que se busca al bajar un desnivel era 25 cm a 30 FPS y 1 cm a 880. Se busca siempre a 25 cm.
//  - Girar: los vehículos pierden 1% del giro por cuadro.
//  - Gancho de la grúa (y capós y paragolpes sueltos): el empujón que lo hamaca se mide contra el cuadro anterior, pero una
//    de las dos velocidades descuenta el centro de masa y la otra no. Al girar, esa diferencia entra entera en cada cuadro.
//  - Agua: samp.dll (0.3.7-R5) duerme hasta 21 ms por cuadro mientras se nada (47 FPS). Sin eso, las salpicaduras salen una
//    vez por cuadro: se reparten al azar para que salgan las mismas por segundo (idea de Framerate Vigilante, MIT).
#include <windows.h>

#define PASO        (*(volatile float *)0xB7CB5C)   // CTimer::ms_fTimeStep: 1.0 = 20 ms
#define PASO_30     (50.0f / 30.0f)
#define RESBALAR    0.012f                          // lo que resbala por un filo a 30 FPS (0,6 m/s)
#define TREPAR_TOPE 0.2f                            // el que ya usa el GTA en el tramo largo de la misma tarea

typedef struct { float x, y, z; } vec;

static float atascado_xyz = 0.01f, atascado_z = 0.004f;
static unsigned azar = 0x9E3779B9;

static float cuadros30(void)                        // cuánto dura este cuadro medido en cuadros de 30 FPS
{
    float p = PASO;
    return p < 0.0f ? 0.0f : p > 5.0f ? 3.0f : p / PASO_30;
}

static void __cdecl frenar_giro(BYTE *fisico)
{
    float e = cuadros30() * -0.01005034f;           // ln 0,99
    float f = 1.0f + e + e * e * 0.5f;              // 0,99 ^ cuadros: e es siempre chico
    vec *giro = (vec *)(fisico + 0x50);
    giro->x *= f; giro->y *= f; giro->z *= f;
}

static vec *__cdecl ajuste_trepar(vec *sale, const vec *d, float paso)
{
    float k = paso > 0.0f ? 1.0f / paso : 0.0f;
    float largo2 = (d->x * d->x + d->y * d->y + d->z * d->z) * k * k;
    if (largo2 > TREPAR_TOPE * TREPAR_TOPE) k *= TREPAR_TOPE / __builtin_sqrtf(largo2);
    sale->x = d->x * k; sale->y = d->y * k; sale->z = d->z * k;
    return sale;
}

static char __fastcall probar_atascado(void *quien, int edx, void *ped, void *eventos)
{
    (void)edx;
    float c = cuadros30();
    atascado_xyz = 0.01f * c;
    atascado_z = 0.004f * c;
    return ((char(__thiscall *)(void *, void *, void *))0x602C00)(quien, ped, eventos);
}

#define PARADO(ped) (*(DWORD *)((ped) + 0x46C) & 3)   // bIsStanding, bWasStanding

static float __cdecl roce(BYTE *quien, float velocidad)     // cuánto puede frenar el roce como mucho
{
    float c = cuadros30();
    if ((quien[0x36] & 7) == 3 && !PARADO(quien) && c < 1.0f) velocidad -= RESBALAR * (1.0f - c);
    return velocidad > 0.0f ? -velocidad : 0.0f;
}

static __attribute__((naked)) void roce_asm(void)           // reemplaza fld [esp+6C]; fchs. edi = la entidad
{
    __asm__("push dword ptr [esp+0x70]\n push edi\n call %P0\n add esp, 8\n ret" :: "i"(roce));
}

static float __cdecl buscar_piso(BYTE *ped)                 // cuánto más abajo de los pies se busca el piso
{
    float p = PASO;
    if (((vec *)(ped + 0x44))->z <= 0.0f && p < PASO_30) p = PASO_30;       // al saltar no se lo pega al piso
    return p * -0.15f;
}

static __attribute__((naked)) void buscar_piso_asm(void)    // reemplaza fmul [-0,15]. st0 = paso, ecx = el personaje
{
    __asm__("fstp st(0)\n push ecx\n push ecx\n call %P0\n pop ecx\n pop ecx\n ret" :: "i"(buscar_piso));
}

static vec *__fastcall velocidad_panel(BYTE *fisico, int edx, vec *sale, vec punto)
{
    (void)edx;
    float c = cuadros30();
    if (c < 1.0f && !(fisico[0x40] & 0x40)) {               // con ese bit el GTA no descuenta el centro de masa
        const float *m = *(const float **)(fisico + 0x14);
        const vec *cm = (const vec *)(fisico + 0xA4);
        c = 1.0f - c;                                       // correr el punto deja descontada solo la parte de este cuadro
        punto.x += (m[0] * cm->x + m[4] * cm->y + m[8] * cm->z) * c;
        punto.y += (m[1] * cm->x + m[5] * cm->y + m[9] * cm->z) * c;
        punto.z += (m[2] * cm->x + m[6] * cm->y + m[10] * cm->z) * c;
    }
    return ((vec *(__thiscall *)(void *, vec *, vec))0x542CE0)(fisico, sale, punto);
}

static BOOL sale_ahora(void)
{
    azar ^= azar << 13; azar ^= azar >> 17; azar ^= azar << 5;
    return (int)(azar >> 8) * (1.0f / 16777216.0f) < cuadros30();
}

static void __fastcall particula(void *t, int edx, int a, int b, int c, int d, int e, int f, int g, int h)
{
    (void)edx;
    if (sale_ahora())
        ((void(__thiscall *)(void *, int, int, int, int, int, int, int, int))0x4AA440)(t, a, b, c, d, e, f, g, h);
}

static void *__fastcall salpicadura(void *t, int edx, int a, int b, int c, int d)
{
    (void)edx;
    return sale_ahora() ? ((void *(__thiscall *)(void *, int, int, int, int))0x4A9BE0)(t, a, b, c, d) : NULL;
}

static BOOL igual(const BYTE *a, const BYTE *b, int n)
{
    while (n--) if (*a++ != *b++) return FALSE;
    return TRUE;
}

static void escribir(BYTE *en, const BYTE *que, int n)
{
    DWORD viejo;
    if (!VirtualProtect(en, n, PAGE_EXECUTE_READWRITE, &viejo)) return;
    for (int i = 0; i < n; i++) ((volatile BYTE *)en)[i] = que[i];
    VirtualProtect(en, n, viejo, &viejo);
    FlushInstructionCache(GetCurrentProcess(), en, n);
}

static void llamada(DWORD en, DWORD antes, void *ahora)     // cambia a quién llama un call
{
    BYTE *p = (BYTE *)en;
    DWORD d = (DWORD)ahora - en - 5;
    if (p[0] == 0xE8 && *(DWORD *)(p + 1) == antes - en - 5) escribir(p + 1, (BYTE *)&d, 4);
}

static void operando(DWORD en, DWORD antes, float *ahora)   // cambia el número de un fmul [dirección]
{
    BYTE *p = (BYTE *)en;
    DWORD d = (DWORD)ahora;
    if (p[0] == 0xD8 && p[1] == 0x0D && *(DWORD *)(p + 2) == antes) escribir(p + 2, (BYTE *)&d, 4);
}

static void saltar_a(DWORD en, const char *antes, void *ahora)  // cambia 6 bytes por un call
{
    BYTE nuevo[6] = { 0xE8, 0, 0, 0, 0, 0x90 };
    *(DWORD *)(nuevo + 1) = (DWORD)ahora - en - 5;
    if (igual((BYTE *)en, (const BYTE *)antes, 6)) escribir((BYTE *)en, nuevo, 6);
}

static void parchar_gta(void)
{
    static const BYTE giro[36] = {
        0xD9,0x46,0x50,0xD8,0x0D,0xD0,0x2C,0x86,0x00,0xD9,0x5E,0x50,
        0xD9,0x46,0x54,0xD8,0x0D,0xD0,0x2C,0x86,0x00,0xD9,0x5E,0x54,
        0xD9,0x46,0x58,0xD8,0x0D,0xD0,0x2C,0x86,0x00,0xD9,0x5E,0x58 };
    BYTE *p = (BYTE *)0x544D29, nuevo[36];
    if (igual(p, giro, 36)) {
        for (int i = 0; i < 36; i++) nuevo[i] = 0x90;
        nuevo[0] = 0x56;                                    // push esi (el vehículo)
        nuevo[1] = 0xE8;                                    // call frenar_giro
        *(DWORD *)(nuevo + 2) = (DWORD)frenar_giro - (0x544D2A + 5);
        nuevo[6] = 0x83; nuevo[7] = 0xC4; nuevo[8] = 4;     // add esp, 4
        escribir(p, nuevo, 36);
    }
    llamada(0x6811F8, 0x4119D0, ajuste_trepar);
    operando(0x602DC7, 0x858C58, &atascado_xyz);
    operando(0x602E2D, 0x859CE0, &atascado_z);
    operando(0x603035, 0x859CE0, &atascado_z);
    llamada(0x6073C4, 0x602C00, probar_atascado);
    saltar_a(0x54555F, "\xD9\x44\x24\x6C\xD9\xE0", roce_asm);
    saltar_a(0x5E2552, "\xD8\x0D\x30\xC3\x86\x00", buscar_piso_asm);
    llamada(0x6F4A14, 0x542CE0, velocidad_panel);
    llamada(0x68ADE2, 0x4AA440, particula);
    llamada(0x68AD31, 0x4AA440, particula);
    llamada(0x68AEBA, 0x4A9BE0, salpicadura);
    llamada(0x68AF15, 0x4A9BE0, salpicadura);
    llamada(0x68AF66, 0x4A9BE0, salpicadura);
    llamada(0x68AFB3, 0x4A9BE0, salpicadura);
}

static void parchar_samp(BYTE *samp)
{
    static const BYTE agua[10] = { 0x83,0xFE,0x16,0x7D,0x70,0xB9,0x15,0x00,0x00,0x00 };  // si ms < 22, Sleep(21 - ms)
    static const BYTE nunca = 0;
    if (igual(samp + 0xA1D24, agua, 10)) escribir(samp + 0xA1D26, &nunca, 1);
}

static DWORD WINAPI esperar_samp(LPVOID p)
{
    (void)p;
    for (int i = 0; i < 1200; i++) { // hasta 2 minutos
        HMODULE s = GetModuleHandleA("samp.dll");
        if (s) { parchar_samp((BYTE *)s); return 0; }
        Sleep(100);
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD motivo, LPVOID r)
{
    (void)r;
    if (motivo == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        if (igual((BYTE *)0x602C00, (const BYTE *)"\x6A\xFF\x64\xA1\x00\x00\x00\x00", 8)) parchar_gta();
        HMODULE s = GetModuleHandleA("samp.dll");
        if (s) parchar_samp((BYTE *)s);
        else CloseHandle(CreateThread(NULL, 0, esperar_samp, NULL, 0, NULL));
    }
    return TRUE;
}
