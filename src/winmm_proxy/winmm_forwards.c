/* Автоматически сгенерировано tools/gen_winmm_forwards.py. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

static FARPROC g_fwd[193];

void winmm_init_forwards(HMODULE sys_winmm)
{
    if (!sys_winmm)
        return;
    g_fwd[0] = GetProcAddress(sys_winmm, (LPCSTR)2);
    g_fwd[1] = GetProcAddress(sys_winmm, "mciExecute");
    g_fwd[2] = GetProcAddress(sys_winmm, "CloseDriver");
    g_fwd[3] = GetProcAddress(sys_winmm, "DefDriverProc");
    g_fwd[4] = GetProcAddress(sys_winmm, "DriverCallback");
    g_fwd[5] = GetProcAddress(sys_winmm, "DrvGetModuleHandle");
    g_fwd[6] = GetProcAddress(sys_winmm, "GetDriverModuleHandle");
    g_fwd[7] = GetProcAddress(sys_winmm, "NotifyCallbackData");
    g_fwd[8] = GetProcAddress(sys_winmm, "OpenDriver");
    g_fwd[9] = GetProcAddress(sys_winmm, "PlaySound");
    g_fwd[10] = GetProcAddress(sys_winmm, "PlaySoundA");
    g_fwd[11] = GetProcAddress(sys_winmm, "PlaySoundW");
    g_fwd[12] = GetProcAddress(sys_winmm, "SendDriverMessage");
    g_fwd[13] = GetProcAddress(sys_winmm, "WOW32DriverCallback");
    g_fwd[14] = GetProcAddress(sys_winmm, "WOW32ResolveMultiMediaHandle");
    g_fwd[15] = GetProcAddress(sys_winmm, "WOWAppExit");
    g_fwd[16] = GetProcAddress(sys_winmm, "aux32Message");
    g_fwd[17] = GetProcAddress(sys_winmm, "auxGetDevCapsA");
    g_fwd[18] = GetProcAddress(sys_winmm, "auxGetDevCapsW");
    g_fwd[19] = GetProcAddress(sys_winmm, "auxGetNumDevs");
    g_fwd[20] = GetProcAddress(sys_winmm, "auxGetVolume");
    g_fwd[21] = GetProcAddress(sys_winmm, "auxOutMessage");
    g_fwd[22] = GetProcAddress(sys_winmm, "auxSetVolume");
    g_fwd[23] = GetProcAddress(sys_winmm, "joy32Message");
    g_fwd[24] = GetProcAddress(sys_winmm, "joyConfigChanged");
    g_fwd[25] = GetProcAddress(sys_winmm, "joyGetDevCapsA");
    g_fwd[26] = GetProcAddress(sys_winmm, "joyGetDevCapsW");
    g_fwd[27] = GetProcAddress(sys_winmm, "joyGetNumDevs");
    g_fwd[28] = GetProcAddress(sys_winmm, "joyGetPos");
    g_fwd[29] = GetProcAddress(sys_winmm, "joyGetPosEx");
    g_fwd[30] = GetProcAddress(sys_winmm, "joyGetThreshold");
    g_fwd[31] = GetProcAddress(sys_winmm, "joyReleaseCapture");
    g_fwd[32] = GetProcAddress(sys_winmm, "joySetCapture");
    g_fwd[33] = GetProcAddress(sys_winmm, "joySetThreshold");
    g_fwd[34] = GetProcAddress(sys_winmm, "mci32Message");
    g_fwd[35] = GetProcAddress(sys_winmm, "mciDriverNotify");
    g_fwd[36] = GetProcAddress(sys_winmm, "mciDriverYield");
    g_fwd[37] = GetProcAddress(sys_winmm, "mciFreeCommandResource");
    g_fwd[38] = GetProcAddress(sys_winmm, "mciGetCreatorTask");
    g_fwd[39] = GetProcAddress(sys_winmm, "mciGetDeviceIDA");
    g_fwd[40] = GetProcAddress(sys_winmm, "mciGetDeviceIDFromElementIDA");
    g_fwd[41] = GetProcAddress(sys_winmm, "mciGetDeviceIDFromElementIDW");
    g_fwd[42] = GetProcAddress(sys_winmm, "mciGetDeviceIDW");
    g_fwd[43] = GetProcAddress(sys_winmm, "mciGetDriverData");
    g_fwd[45] = GetProcAddress(sys_winmm, "mciGetErrorStringW");
    g_fwd[46] = GetProcAddress(sys_winmm, "mciGetYieldProc");
    g_fwd[47] = GetProcAddress(sys_winmm, "mciLoadCommandResource");
    g_fwd[49] = GetProcAddress(sys_winmm, "mciSendCommandW");
    g_fwd[50] = GetProcAddress(sys_winmm, "mciSendStringA");
    g_fwd[51] = GetProcAddress(sys_winmm, "mciSendStringW");
    g_fwd[52] = GetProcAddress(sys_winmm, "mciSetDriverData");
    g_fwd[53] = GetProcAddress(sys_winmm, "mciSetYieldProc");
    g_fwd[54] = GetProcAddress(sys_winmm, "mid32Message");
    g_fwd[55] = GetProcAddress(sys_winmm, "midiConnect");
    g_fwd[56] = GetProcAddress(sys_winmm, "midiDisconnect");
    g_fwd[57] = GetProcAddress(sys_winmm, "midiInAddBuffer");
    g_fwd[58] = GetProcAddress(sys_winmm, "midiInClose");
    g_fwd[59] = GetProcAddress(sys_winmm, "midiInGetDevCapsA");
    g_fwd[60] = GetProcAddress(sys_winmm, "midiInGetDevCapsW");
    g_fwd[61] = GetProcAddress(sys_winmm, "midiInGetErrorTextA");
    g_fwd[62] = GetProcAddress(sys_winmm, "midiInGetErrorTextW");
    g_fwd[63] = GetProcAddress(sys_winmm, "midiInGetID");
    g_fwd[64] = GetProcAddress(sys_winmm, "midiInGetNumDevs");
    g_fwd[65] = GetProcAddress(sys_winmm, "midiInMessage");
    g_fwd[66] = GetProcAddress(sys_winmm, "midiInOpen");
    g_fwd[67] = GetProcAddress(sys_winmm, "midiInPrepareHeader");
    g_fwd[68] = GetProcAddress(sys_winmm, "midiInReset");
    g_fwd[69] = GetProcAddress(sys_winmm, "midiInStart");
    g_fwd[70] = GetProcAddress(sys_winmm, "midiInStop");
    g_fwd[71] = GetProcAddress(sys_winmm, "midiInUnprepareHeader");
    g_fwd[72] = GetProcAddress(sys_winmm, "midiOutCacheDrumPatches");
    g_fwd[73] = GetProcAddress(sys_winmm, "midiOutCachePatches");
    g_fwd[74] = GetProcAddress(sys_winmm, "midiOutClose");
    g_fwd[75] = GetProcAddress(sys_winmm, "midiOutGetDevCapsA");
    g_fwd[76] = GetProcAddress(sys_winmm, "midiOutGetDevCapsW");
    g_fwd[77] = GetProcAddress(sys_winmm, "midiOutGetErrorTextA");
    g_fwd[78] = GetProcAddress(sys_winmm, "midiOutGetErrorTextW");
    g_fwd[79] = GetProcAddress(sys_winmm, "midiOutGetID");
    g_fwd[80] = GetProcAddress(sys_winmm, "midiOutGetNumDevs");
    g_fwd[81] = GetProcAddress(sys_winmm, "midiOutGetVolume");
    g_fwd[82] = GetProcAddress(sys_winmm, "midiOutLongMsg");
    g_fwd[83] = GetProcAddress(sys_winmm, "midiOutMessage");
    g_fwd[84] = GetProcAddress(sys_winmm, "midiOutOpen");
    g_fwd[85] = GetProcAddress(sys_winmm, "midiOutPrepareHeader");
    g_fwd[86] = GetProcAddress(sys_winmm, "midiOutReset");
    g_fwd[87] = GetProcAddress(sys_winmm, "midiOutSetVolume");
    g_fwd[88] = GetProcAddress(sys_winmm, "midiOutShortMsg");
    g_fwd[89] = GetProcAddress(sys_winmm, "midiOutUnprepareHeader");
    g_fwd[90] = GetProcAddress(sys_winmm, "midiStreamClose");
    g_fwd[91] = GetProcAddress(sys_winmm, "midiStreamOpen");
    g_fwd[92] = GetProcAddress(sys_winmm, "midiStreamOut");
    g_fwd[93] = GetProcAddress(sys_winmm, "midiStreamPause");
    g_fwd[94] = GetProcAddress(sys_winmm, "midiStreamPosition");
    g_fwd[95] = GetProcAddress(sys_winmm, "midiStreamProperty");
    g_fwd[96] = GetProcAddress(sys_winmm, "midiStreamRestart");
    g_fwd[97] = GetProcAddress(sys_winmm, "midiStreamStop");
    g_fwd[98] = GetProcAddress(sys_winmm, "mixerClose");
    g_fwd[99] = GetProcAddress(sys_winmm, "mixerGetControlDetailsA");
    g_fwd[100] = GetProcAddress(sys_winmm, "mixerGetControlDetailsW");
    g_fwd[101] = GetProcAddress(sys_winmm, "mixerGetDevCapsA");
    g_fwd[102] = GetProcAddress(sys_winmm, "mixerGetDevCapsW");
    g_fwd[103] = GetProcAddress(sys_winmm, "mixerGetID");
    g_fwd[104] = GetProcAddress(sys_winmm, "mixerGetLineControlsA");
    g_fwd[105] = GetProcAddress(sys_winmm, "mixerGetLineControlsW");
    g_fwd[106] = GetProcAddress(sys_winmm, "mixerGetLineInfoA");
    g_fwd[107] = GetProcAddress(sys_winmm, "mixerGetLineInfoW");
    g_fwd[108] = GetProcAddress(sys_winmm, "mixerGetNumDevs");
    g_fwd[109] = GetProcAddress(sys_winmm, "mixerMessage");
    g_fwd[110] = GetProcAddress(sys_winmm, "mixerOpen");
    g_fwd[111] = GetProcAddress(sys_winmm, "mixerSetControlDetails");
    g_fwd[112] = GetProcAddress(sys_winmm, "mmDrvInstall");
    g_fwd[113] = GetProcAddress(sys_winmm, "mmGetCurrentTask");
    g_fwd[114] = GetProcAddress(sys_winmm, "mmTaskBlock");
    g_fwd[115] = GetProcAddress(sys_winmm, "mmTaskCreate");
    g_fwd[116] = GetProcAddress(sys_winmm, "mmTaskSignal");
    g_fwd[117] = GetProcAddress(sys_winmm, "mmTaskYield");
    g_fwd[118] = GetProcAddress(sys_winmm, "mmioAdvance");
    g_fwd[119] = GetProcAddress(sys_winmm, "mmioAscend");
    g_fwd[120] = GetProcAddress(sys_winmm, "mmioClose");
    g_fwd[121] = GetProcAddress(sys_winmm, "mmioCreateChunk");
    g_fwd[122] = GetProcAddress(sys_winmm, "mmioDescend");
    g_fwd[123] = GetProcAddress(sys_winmm, "mmioFlush");
    g_fwd[124] = GetProcAddress(sys_winmm, "mmioGetInfo");
    g_fwd[125] = GetProcAddress(sys_winmm, "mmioInstallIOProcA");
    g_fwd[126] = GetProcAddress(sys_winmm, "mmioInstallIOProcW");
    g_fwd[127] = GetProcAddress(sys_winmm, "mmioOpenA");
    g_fwd[128] = GetProcAddress(sys_winmm, "mmioOpenW");
    g_fwd[129] = GetProcAddress(sys_winmm, "mmioRead");
    g_fwd[130] = GetProcAddress(sys_winmm, "mmioRenameA");
    g_fwd[131] = GetProcAddress(sys_winmm, "mmioRenameW");
    g_fwd[132] = GetProcAddress(sys_winmm, "mmioSeek");
    g_fwd[133] = GetProcAddress(sys_winmm, "mmioSendMessage");
    g_fwd[134] = GetProcAddress(sys_winmm, "mmioSetBuffer");
    g_fwd[135] = GetProcAddress(sys_winmm, "mmioSetInfo");
    g_fwd[136] = GetProcAddress(sys_winmm, "mmioStringToFOURCCA");
    g_fwd[137] = GetProcAddress(sys_winmm, "mmioStringToFOURCCW");
    g_fwd[138] = GetProcAddress(sys_winmm, "mmioWrite");
    g_fwd[139] = GetProcAddress(sys_winmm, "mmsystemGetVersion");
    g_fwd[140] = GetProcAddress(sys_winmm, "mod32Message");
    g_fwd[141] = GetProcAddress(sys_winmm, "mxd32Message");
    g_fwd[142] = GetProcAddress(sys_winmm, "sndPlaySoundA");
    g_fwd[143] = GetProcAddress(sys_winmm, "sndPlaySoundW");
    g_fwd[144] = GetProcAddress(sys_winmm, "tid32Message");
    g_fwd[145] = GetProcAddress(sys_winmm, "timeBeginPeriod");
    g_fwd[146] = GetProcAddress(sys_winmm, "timeEndPeriod");
    g_fwd[147] = GetProcAddress(sys_winmm, "timeGetDevCaps");
    g_fwd[148] = GetProcAddress(sys_winmm, "timeGetSystemTime");
    g_fwd[149] = GetProcAddress(sys_winmm, "timeGetTime");
    g_fwd[150] = GetProcAddress(sys_winmm, "timeKillEvent");
    g_fwd[151] = GetProcAddress(sys_winmm, "timeSetEvent");
    g_fwd[152] = GetProcAddress(sys_winmm, "waveInAddBuffer");
    g_fwd[153] = GetProcAddress(sys_winmm, "waveInClose");
    g_fwd[154] = GetProcAddress(sys_winmm, "waveInGetDevCapsA");
    g_fwd[155] = GetProcAddress(sys_winmm, "waveInGetDevCapsW");
    g_fwd[156] = GetProcAddress(sys_winmm, "waveInGetErrorTextA");
    g_fwd[157] = GetProcAddress(sys_winmm, "waveInGetErrorTextW");
    g_fwd[158] = GetProcAddress(sys_winmm, "waveInGetID");
    g_fwd[159] = GetProcAddress(sys_winmm, "waveInGetNumDevs");
    g_fwd[160] = GetProcAddress(sys_winmm, "waveInGetPosition");
    g_fwd[161] = GetProcAddress(sys_winmm, "waveInMessage");
    g_fwd[162] = GetProcAddress(sys_winmm, "waveInOpen");
    g_fwd[163] = GetProcAddress(sys_winmm, "waveInPrepareHeader");
    g_fwd[164] = GetProcAddress(sys_winmm, "waveInReset");
    g_fwd[165] = GetProcAddress(sys_winmm, "waveInStart");
    g_fwd[166] = GetProcAddress(sys_winmm, "waveInStop");
    g_fwd[167] = GetProcAddress(sys_winmm, "waveInUnprepareHeader");
    g_fwd[168] = GetProcAddress(sys_winmm, "waveOutBreakLoop");
    g_fwd[169] = GetProcAddress(sys_winmm, "waveOutClose");
    g_fwd[170] = GetProcAddress(sys_winmm, "waveOutGetDevCapsA");
    g_fwd[171] = GetProcAddress(sys_winmm, "waveOutGetDevCapsW");
    g_fwd[172] = GetProcAddress(sys_winmm, "waveOutGetErrorTextA");
    g_fwd[173] = GetProcAddress(sys_winmm, "waveOutGetErrorTextW");
    g_fwd[174] = GetProcAddress(sys_winmm, "waveOutGetID");
    g_fwd[175] = GetProcAddress(sys_winmm, "waveOutGetNumDevs");
    g_fwd[176] = GetProcAddress(sys_winmm, "waveOutGetPitch");
    g_fwd[177] = GetProcAddress(sys_winmm, "waveOutGetPlaybackRate");
    g_fwd[178] = GetProcAddress(sys_winmm, "waveOutGetPosition");
    g_fwd[179] = GetProcAddress(sys_winmm, "waveOutGetVolume");
    g_fwd[180] = GetProcAddress(sys_winmm, "waveOutMessage");
    g_fwd[181] = GetProcAddress(sys_winmm, "waveOutOpen");
    g_fwd[182] = GetProcAddress(sys_winmm, "waveOutPause");
    g_fwd[183] = GetProcAddress(sys_winmm, "waveOutPrepareHeader");
    g_fwd[184] = GetProcAddress(sys_winmm, "waveOutReset");
    g_fwd[185] = GetProcAddress(sys_winmm, "waveOutRestart");
    g_fwd[186] = GetProcAddress(sys_winmm, "waveOutSetPitch");
    g_fwd[187] = GetProcAddress(sys_winmm, "waveOutSetPlaybackRate");
    g_fwd[188] = GetProcAddress(sys_winmm, "waveOutSetVolume");
    g_fwd[189] = GetProcAddress(sys_winmm, "waveOutUnprepareHeader");
    g_fwd[190] = GetProcAddress(sys_winmm, "waveOutWrite");
    g_fwd[191] = GetProcAddress(sys_winmm, "wid32Message");
    g_fwd[192] = GetProcAddress(sys_winmm, "wod32Message");
}

__declspec(naked) void fwd_0(void)
{
    __asm jmp dword ptr [g_fwd + 0]
}

__declspec(naked) void fwd_1(void)
{
    __asm jmp dword ptr [g_fwd + 4]
}

__declspec(naked) void fwd_2(void)
{
    __asm jmp dword ptr [g_fwd + 8]
}

__declspec(naked) void fwd_3(void)
{
    __asm jmp dword ptr [g_fwd + 12]
}

__declspec(naked) void fwd_4(void)
{
    __asm jmp dword ptr [g_fwd + 16]
}

__declspec(naked) void fwd_5(void)
{
    __asm jmp dword ptr [g_fwd + 20]
}

__declspec(naked) void fwd_6(void)
{
    __asm jmp dword ptr [g_fwd + 24]
}

__declspec(naked) void fwd_7(void)
{
    __asm jmp dword ptr [g_fwd + 28]
}

__declspec(naked) void fwd_8(void)
{
    __asm jmp dword ptr [g_fwd + 32]
}

__declspec(naked) void fwd_9(void)
{
    __asm jmp dword ptr [g_fwd + 36]
}

__declspec(naked) void fwd_10(void)
{
    __asm jmp dword ptr [g_fwd + 40]
}

__declspec(naked) void fwd_11(void)
{
    __asm jmp dword ptr [g_fwd + 44]
}

__declspec(naked) void fwd_12(void)
{
    __asm jmp dword ptr [g_fwd + 48]
}

__declspec(naked) void fwd_13(void)
{
    __asm jmp dword ptr [g_fwd + 52]
}

__declspec(naked) void fwd_14(void)
{
    __asm jmp dword ptr [g_fwd + 56]
}

__declspec(naked) void fwd_15(void)
{
    __asm jmp dword ptr [g_fwd + 60]
}

__declspec(naked) void fwd_16(void)
{
    __asm jmp dword ptr [g_fwd + 64]
}

__declspec(naked) void fwd_17(void)
{
    __asm jmp dword ptr [g_fwd + 68]
}

__declspec(naked) void fwd_18(void)
{
    __asm jmp dword ptr [g_fwd + 72]
}

__declspec(naked) void fwd_19(void)
{
    __asm jmp dword ptr [g_fwd + 76]
}

__declspec(naked) void fwd_20(void)
{
    __asm jmp dword ptr [g_fwd + 80]
}

__declspec(naked) void fwd_21(void)
{
    __asm jmp dword ptr [g_fwd + 84]
}

__declspec(naked) void fwd_22(void)
{
    __asm jmp dword ptr [g_fwd + 88]
}

__declspec(naked) void fwd_23(void)
{
    __asm jmp dword ptr [g_fwd + 92]
}

__declspec(naked) void fwd_24(void)
{
    __asm jmp dword ptr [g_fwd + 96]
}

__declspec(naked) void fwd_25(void)
{
    __asm jmp dword ptr [g_fwd + 100]
}

__declspec(naked) void fwd_26(void)
{
    __asm jmp dword ptr [g_fwd + 104]
}

__declspec(naked) void fwd_27(void)
{
    __asm jmp dword ptr [g_fwd + 108]
}

__declspec(naked) void fwd_28(void)
{
    __asm jmp dword ptr [g_fwd + 112]
}

__declspec(naked) void fwd_29(void)
{
    __asm jmp dword ptr [g_fwd + 116]
}

__declspec(naked) void fwd_30(void)
{
    __asm jmp dword ptr [g_fwd + 120]
}

__declspec(naked) void fwd_31(void)
{
    __asm jmp dword ptr [g_fwd + 124]
}

__declspec(naked) void fwd_32(void)
{
    __asm jmp dword ptr [g_fwd + 128]
}

__declspec(naked) void fwd_33(void)
{
    __asm jmp dword ptr [g_fwd + 132]
}

__declspec(naked) void fwd_34(void)
{
    __asm jmp dword ptr [g_fwd + 136]
}

__declspec(naked) void fwd_35(void)
{
    __asm jmp dword ptr [g_fwd + 140]
}

__declspec(naked) void fwd_36(void)
{
    __asm jmp dword ptr [g_fwd + 144]
}

__declspec(naked) void fwd_37(void)
{
    __asm jmp dword ptr [g_fwd + 148]
}

__declspec(naked) void fwd_38(void)
{
    __asm jmp dword ptr [g_fwd + 152]
}

__declspec(naked) void fwd_39(void)
{
    __asm jmp dword ptr [g_fwd + 156]
}

__declspec(naked) void fwd_40(void)
{
    __asm jmp dword ptr [g_fwd + 160]
}

__declspec(naked) void fwd_41(void)
{
    __asm jmp dword ptr [g_fwd + 164]
}

__declspec(naked) void fwd_42(void)
{
    __asm jmp dword ptr [g_fwd + 168]
}

__declspec(naked) void fwd_43(void)
{
    __asm jmp dword ptr [g_fwd + 172]
}

__declspec(naked) void fwd_45(void)
{
    __asm jmp dword ptr [g_fwd + 180]
}

__declspec(naked) void fwd_46(void)
{
    __asm jmp dword ptr [g_fwd + 184]
}

__declspec(naked) void fwd_47(void)
{
    __asm jmp dword ptr [g_fwd + 188]
}

__declspec(naked) void fwd_49(void)
{
    __asm jmp dword ptr [g_fwd + 196]
}

__declspec(naked) void fwd_50(void)
{
    __asm jmp dword ptr [g_fwd + 200]
}

__declspec(naked) void fwd_51(void)
{
    __asm jmp dword ptr [g_fwd + 204]
}

__declspec(naked) void fwd_52(void)
{
    __asm jmp dword ptr [g_fwd + 208]
}

__declspec(naked) void fwd_53(void)
{
    __asm jmp dword ptr [g_fwd + 212]
}

__declspec(naked) void fwd_54(void)
{
    __asm jmp dword ptr [g_fwd + 216]
}

__declspec(naked) void fwd_55(void)
{
    __asm jmp dword ptr [g_fwd + 220]
}

__declspec(naked) void fwd_56(void)
{
    __asm jmp dword ptr [g_fwd + 224]
}

__declspec(naked) void fwd_57(void)
{
    __asm jmp dword ptr [g_fwd + 228]
}

__declspec(naked) void fwd_58(void)
{
    __asm jmp dword ptr [g_fwd + 232]
}

__declspec(naked) void fwd_59(void)
{
    __asm jmp dword ptr [g_fwd + 236]
}

__declspec(naked) void fwd_60(void)
{
    __asm jmp dword ptr [g_fwd + 240]
}

__declspec(naked) void fwd_61(void)
{
    __asm jmp dword ptr [g_fwd + 244]
}

__declspec(naked) void fwd_62(void)
{
    __asm jmp dword ptr [g_fwd + 248]
}

__declspec(naked) void fwd_63(void)
{
    __asm jmp dword ptr [g_fwd + 252]
}

__declspec(naked) void fwd_64(void)
{
    __asm jmp dword ptr [g_fwd + 256]
}

__declspec(naked) void fwd_65(void)
{
    __asm jmp dword ptr [g_fwd + 260]
}

__declspec(naked) void fwd_66(void)
{
    __asm jmp dword ptr [g_fwd + 264]
}

__declspec(naked) void fwd_67(void)
{
    __asm jmp dword ptr [g_fwd + 268]
}

__declspec(naked) void fwd_68(void)
{
    __asm jmp dword ptr [g_fwd + 272]
}

__declspec(naked) void fwd_69(void)
{
    __asm jmp dword ptr [g_fwd + 276]
}

__declspec(naked) void fwd_70(void)
{
    __asm jmp dword ptr [g_fwd + 280]
}

__declspec(naked) void fwd_71(void)
{
    __asm jmp dword ptr [g_fwd + 284]
}

__declspec(naked) void fwd_72(void)
{
    __asm jmp dword ptr [g_fwd + 288]
}

__declspec(naked) void fwd_73(void)
{
    __asm jmp dword ptr [g_fwd + 292]
}

__declspec(naked) void fwd_74(void)
{
    __asm jmp dword ptr [g_fwd + 296]
}

__declspec(naked) void fwd_75(void)
{
    __asm jmp dword ptr [g_fwd + 300]
}

__declspec(naked) void fwd_76(void)
{
    __asm jmp dword ptr [g_fwd + 304]
}

__declspec(naked) void fwd_77(void)
{
    __asm jmp dword ptr [g_fwd + 308]
}

__declspec(naked) void fwd_78(void)
{
    __asm jmp dword ptr [g_fwd + 312]
}

__declspec(naked) void fwd_79(void)
{
    __asm jmp dword ptr [g_fwd + 316]
}

__declspec(naked) void fwd_80(void)
{
    __asm jmp dword ptr [g_fwd + 320]
}

__declspec(naked) void fwd_81(void)
{
    __asm jmp dword ptr [g_fwd + 324]
}

__declspec(naked) void fwd_82(void)
{
    __asm jmp dword ptr [g_fwd + 328]
}

__declspec(naked) void fwd_83(void)
{
    __asm jmp dword ptr [g_fwd + 332]
}

__declspec(naked) void fwd_84(void)
{
    __asm jmp dword ptr [g_fwd + 336]
}

__declspec(naked) void fwd_85(void)
{
    __asm jmp dword ptr [g_fwd + 340]
}

__declspec(naked) void fwd_86(void)
{
    __asm jmp dword ptr [g_fwd + 344]
}

__declspec(naked) void fwd_87(void)
{
    __asm jmp dword ptr [g_fwd + 348]
}

__declspec(naked) void fwd_88(void)
{
    __asm jmp dword ptr [g_fwd + 352]
}

__declspec(naked) void fwd_89(void)
{
    __asm jmp dword ptr [g_fwd + 356]
}

__declspec(naked) void fwd_90(void)
{
    __asm jmp dword ptr [g_fwd + 360]
}

__declspec(naked) void fwd_91(void)
{
    __asm jmp dword ptr [g_fwd + 364]
}

__declspec(naked) void fwd_92(void)
{
    __asm jmp dword ptr [g_fwd + 368]
}

__declspec(naked) void fwd_93(void)
{
    __asm jmp dword ptr [g_fwd + 372]
}

__declspec(naked) void fwd_94(void)
{
    __asm jmp dword ptr [g_fwd + 376]
}

__declspec(naked) void fwd_95(void)
{
    __asm jmp dword ptr [g_fwd + 380]
}

__declspec(naked) void fwd_96(void)
{
    __asm jmp dword ptr [g_fwd + 384]
}

__declspec(naked) void fwd_97(void)
{
    __asm jmp dword ptr [g_fwd + 388]
}

__declspec(naked) void fwd_98(void)
{
    __asm jmp dword ptr [g_fwd + 392]
}

__declspec(naked) void fwd_99(void)
{
    __asm jmp dword ptr [g_fwd + 396]
}

__declspec(naked) void fwd_100(void)
{
    __asm jmp dword ptr [g_fwd + 400]
}

__declspec(naked) void fwd_101(void)
{
    __asm jmp dword ptr [g_fwd + 404]
}

__declspec(naked) void fwd_102(void)
{
    __asm jmp dword ptr [g_fwd + 408]
}

__declspec(naked) void fwd_103(void)
{
    __asm jmp dword ptr [g_fwd + 412]
}

__declspec(naked) void fwd_104(void)
{
    __asm jmp dword ptr [g_fwd + 416]
}

__declspec(naked) void fwd_105(void)
{
    __asm jmp dword ptr [g_fwd + 420]
}

__declspec(naked) void fwd_106(void)
{
    __asm jmp dword ptr [g_fwd + 424]
}

__declspec(naked) void fwd_107(void)
{
    __asm jmp dword ptr [g_fwd + 428]
}

__declspec(naked) void fwd_108(void)
{
    __asm jmp dword ptr [g_fwd + 432]
}

__declspec(naked) void fwd_109(void)
{
    __asm jmp dword ptr [g_fwd + 436]
}

__declspec(naked) void fwd_110(void)
{
    __asm jmp dword ptr [g_fwd + 440]
}

__declspec(naked) void fwd_111(void)
{
    __asm jmp dword ptr [g_fwd + 444]
}

__declspec(naked) void fwd_112(void)
{
    __asm jmp dword ptr [g_fwd + 448]
}

__declspec(naked) void fwd_113(void)
{
    __asm jmp dword ptr [g_fwd + 452]
}

__declspec(naked) void fwd_114(void)
{
    __asm jmp dword ptr [g_fwd + 456]
}

__declspec(naked) void fwd_115(void)
{
    __asm jmp dword ptr [g_fwd + 460]
}

__declspec(naked) void fwd_116(void)
{
    __asm jmp dword ptr [g_fwd + 464]
}

__declspec(naked) void fwd_117(void)
{
    __asm jmp dword ptr [g_fwd + 468]
}

__declspec(naked) void fwd_118(void)
{
    __asm jmp dword ptr [g_fwd + 472]
}

__declspec(naked) void fwd_119(void)
{
    __asm jmp dword ptr [g_fwd + 476]
}

__declspec(naked) void fwd_120(void)
{
    __asm jmp dword ptr [g_fwd + 480]
}

__declspec(naked) void fwd_121(void)
{
    __asm jmp dword ptr [g_fwd + 484]
}

__declspec(naked) void fwd_122(void)
{
    __asm jmp dword ptr [g_fwd + 488]
}

__declspec(naked) void fwd_123(void)
{
    __asm jmp dword ptr [g_fwd + 492]
}

__declspec(naked) void fwd_124(void)
{
    __asm jmp dword ptr [g_fwd + 496]
}

__declspec(naked) void fwd_125(void)
{
    __asm jmp dword ptr [g_fwd + 500]
}

__declspec(naked) void fwd_126(void)
{
    __asm jmp dword ptr [g_fwd + 504]
}

__declspec(naked) void fwd_127(void)
{
    __asm jmp dword ptr [g_fwd + 508]
}

__declspec(naked) void fwd_128(void)
{
    __asm jmp dword ptr [g_fwd + 512]
}

__declspec(naked) void fwd_129(void)
{
    __asm jmp dword ptr [g_fwd + 516]
}

__declspec(naked) void fwd_130(void)
{
    __asm jmp dword ptr [g_fwd + 520]
}

__declspec(naked) void fwd_131(void)
{
    __asm jmp dword ptr [g_fwd + 524]
}

__declspec(naked) void fwd_132(void)
{
    __asm jmp dword ptr [g_fwd + 528]
}

__declspec(naked) void fwd_133(void)
{
    __asm jmp dword ptr [g_fwd + 532]
}

__declspec(naked) void fwd_134(void)
{
    __asm jmp dword ptr [g_fwd + 536]
}

__declspec(naked) void fwd_135(void)
{
    __asm jmp dword ptr [g_fwd + 540]
}

__declspec(naked) void fwd_136(void)
{
    __asm jmp dword ptr [g_fwd + 544]
}

__declspec(naked) void fwd_137(void)
{
    __asm jmp dword ptr [g_fwd + 548]
}

__declspec(naked) void fwd_138(void)
{
    __asm jmp dword ptr [g_fwd + 552]
}

__declspec(naked) void fwd_139(void)
{
    __asm jmp dword ptr [g_fwd + 556]
}

__declspec(naked) void fwd_140(void)
{
    __asm jmp dword ptr [g_fwd + 560]
}

__declspec(naked) void fwd_141(void)
{
    __asm jmp dword ptr [g_fwd + 564]
}

__declspec(naked) void fwd_142(void)
{
    __asm jmp dword ptr [g_fwd + 568]
}

__declspec(naked) void fwd_143(void)
{
    __asm jmp dword ptr [g_fwd + 572]
}

__declspec(naked) void fwd_144(void)
{
    __asm jmp dword ptr [g_fwd + 576]
}

__declspec(naked) void fwd_145(void)
{
    __asm jmp dword ptr [g_fwd + 580]
}

__declspec(naked) void fwd_146(void)
{
    __asm jmp dword ptr [g_fwd + 584]
}

__declspec(naked) void fwd_147(void)
{
    __asm jmp dword ptr [g_fwd + 588]
}

__declspec(naked) void fwd_148(void)
{
    __asm jmp dword ptr [g_fwd + 592]
}

__declspec(naked) void fwd_149(void)
{
    __asm jmp dword ptr [g_fwd + 596]
}

__declspec(naked) void fwd_150(void)
{
    __asm jmp dword ptr [g_fwd + 600]
}

__declspec(naked) void fwd_151(void)
{
    __asm jmp dword ptr [g_fwd + 604]
}

__declspec(naked) void fwd_152(void)
{
    __asm jmp dword ptr [g_fwd + 608]
}

__declspec(naked) void fwd_153(void)
{
    __asm jmp dword ptr [g_fwd + 612]
}

__declspec(naked) void fwd_154(void)
{
    __asm jmp dword ptr [g_fwd + 616]
}

__declspec(naked) void fwd_155(void)
{
    __asm jmp dword ptr [g_fwd + 620]
}

__declspec(naked) void fwd_156(void)
{
    __asm jmp dword ptr [g_fwd + 624]
}

__declspec(naked) void fwd_157(void)
{
    __asm jmp dword ptr [g_fwd + 628]
}

__declspec(naked) void fwd_158(void)
{
    __asm jmp dword ptr [g_fwd + 632]
}

__declspec(naked) void fwd_159(void)
{
    __asm jmp dword ptr [g_fwd + 636]
}

__declspec(naked) void fwd_160(void)
{
    __asm jmp dword ptr [g_fwd + 640]
}

__declspec(naked) void fwd_161(void)
{
    __asm jmp dword ptr [g_fwd + 644]
}

__declspec(naked) void fwd_162(void)
{
    __asm jmp dword ptr [g_fwd + 648]
}

__declspec(naked) void fwd_163(void)
{
    __asm jmp dword ptr [g_fwd + 652]
}

__declspec(naked) void fwd_164(void)
{
    __asm jmp dword ptr [g_fwd + 656]
}

__declspec(naked) void fwd_165(void)
{
    __asm jmp dword ptr [g_fwd + 660]
}

__declspec(naked) void fwd_166(void)
{
    __asm jmp dword ptr [g_fwd + 664]
}

__declspec(naked) void fwd_167(void)
{
    __asm jmp dword ptr [g_fwd + 668]
}

__declspec(naked) void fwd_168(void)
{
    __asm jmp dword ptr [g_fwd + 672]
}

__declspec(naked) void fwd_169(void)
{
    __asm jmp dword ptr [g_fwd + 676]
}

__declspec(naked) void fwd_170(void)
{
    __asm jmp dword ptr [g_fwd + 680]
}

__declspec(naked) void fwd_171(void)
{
    __asm jmp dword ptr [g_fwd + 684]
}

__declspec(naked) void fwd_172(void)
{
    __asm jmp dword ptr [g_fwd + 688]
}

__declspec(naked) void fwd_173(void)
{
    __asm jmp dword ptr [g_fwd + 692]
}

__declspec(naked) void fwd_174(void)
{
    __asm jmp dword ptr [g_fwd + 696]
}

__declspec(naked) void fwd_175(void)
{
    __asm jmp dword ptr [g_fwd + 700]
}

__declspec(naked) void fwd_176(void)
{
    __asm jmp dword ptr [g_fwd + 704]
}

__declspec(naked) void fwd_177(void)
{
    __asm jmp dword ptr [g_fwd + 708]
}

__declspec(naked) void fwd_178(void)
{
    __asm jmp dword ptr [g_fwd + 712]
}

__declspec(naked) void fwd_179(void)
{
    __asm jmp dword ptr [g_fwd + 716]
}

__declspec(naked) void fwd_180(void)
{
    __asm jmp dword ptr [g_fwd + 720]
}

__declspec(naked) void fwd_181(void)
{
    __asm jmp dword ptr [g_fwd + 724]
}

__declspec(naked) void fwd_182(void)
{
    __asm jmp dword ptr [g_fwd + 728]
}

__declspec(naked) void fwd_183(void)
{
    __asm jmp dword ptr [g_fwd + 732]
}

__declspec(naked) void fwd_184(void)
{
    __asm jmp dword ptr [g_fwd + 736]
}

__declspec(naked) void fwd_185(void)
{
    __asm jmp dword ptr [g_fwd + 740]
}

__declspec(naked) void fwd_186(void)
{
    __asm jmp dword ptr [g_fwd + 744]
}

__declspec(naked) void fwd_187(void)
{
    __asm jmp dword ptr [g_fwd + 748]
}

__declspec(naked) void fwd_188(void)
{
    __asm jmp dword ptr [g_fwd + 752]
}

__declspec(naked) void fwd_189(void)
{
    __asm jmp dword ptr [g_fwd + 756]
}

__declspec(naked) void fwd_190(void)
{
    __asm jmp dword ptr [g_fwd + 760]
}

__declspec(naked) void fwd_191(void)
{
    __asm jmp dword ptr [g_fwd + 764]
}

__declspec(naked) void fwd_192(void)
{
    __asm jmp dword ptr [g_fwd + 768]
}
