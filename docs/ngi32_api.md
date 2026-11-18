# Спецификация экспортов NGI32.DLL

Сгенерировано `tools/export_spec.py`. Соглашение о вызове определено эвристически по `ret`.

Всего экспортов: 111; используются игрой: 68; не используются никем: 42.

| Ord | Имя | VA | Вызов | Арг. | Инстр. до ret | Кем используется |
|---|---|---|---|---|---|---|
| 1 | `vrtBind` | 0x1000f060 | stdcall | 6 | 283 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 2 | `vrtUnbind` | 0x1000f4a0 | stdcall | 1 | 34 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 3 | `vrtSetViewPos` | 0x100011e0 | stdcall | 2 | 115 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 4 | `vrtSetFadeTable` | 0x10014f30 | stdcall | 6 | 14 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 5 | `vrtSetCameraParam` | 0x100016b0 | stdcall | 2 | 77 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 6 | `vrtSetCamera` | 0x100017a0 | stdcall | 2 | 3 | — |
| 7 | `vrtSetOrigin` | 0x1000f520 | stdcall | 3 | 6 | PARKAN.EXE |
| 8 | `vrtGetViewPos` | 0x100017b0 | stdcall | 2 | 10 | — |
| 9 | `vrtGetCameraParam` | 0x100017d0 | stdcall | 2 | 17 | WALK3D.DLL |
| 10 | `vrtSetFadeRatio` | 0x10010c00 | stdcall | 2 | 4 | PARKAN.EXE, WALK3D.DLL |
| 11 | `vrtSetScan` | 0x1000f540 | stdcall | 2 | 4 | — |
| 12 | `vrtSetBuffer` | 0x1000f550 | stdcall | 2 | 38 | PARKAN.EXE, WALK3D.DLL |
| 13 | `vrtSetClipRect` | 0x1000f5e0 | stdcall | 5 | 56 | PARKAN.EXE, PINST.EXE |
| 14 | `vrtFlush` | 0x10010560 | stdcall | 1 | 145 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 15 | `vrtPutPixel` | 0x10010c10 | stdcall | 4 | 97 | PARKAN.EXE |
| 16 | `vrtPutNgb` | 0x10010d30 | stdcall | 2 | 351 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 17 | `vrtLine` | 0x10012080 | stdcall | 7 | 184 | PARKAN.EXE, WALK3D.DLL |
| 18 | `vrtRectangle` | 0x100122e0 | stdcall | 6 | 310 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 19 | `vrtEllipse` | 0x100127b0 | stdcall | 7 | 466 | PARKAN.EXE |
| 20 | `vrtPutDib` | 0x10012ce0 | stdcall | 2 | 39 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 21 | `vrtTextOut` | 0x10014230 | stdcall | 6 | 46 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 22 | `vrtStretchNgb` | 0x100142b0 | stdcall | 6 | 319 | PARKAN.EXE |
| 23 | `vrtSetRasterMode` | 0x1000f9c0 | stdcall | 2 | 16 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 24 | `vrtRedrawRect` | 0x10010740 | stdcall | 5 | 280 | PARKAN.EXE |
| 25 | `vrtRotateImage` | 0x10014bb0 | stdcall | 7 | 261 | — |
| 26 | `vrtRotateImageOld` | 0x10014720 | stdcall | 8 | 393 | PARKAN.EXE |
| 27 | `vrtBrowse` | 0x10008850 | stdcall | 4 | 24 | — |
| 28 | `vrtGetCmp` | 0x10014ea0 | stdcall | 1 | 5 | — |
| 29 | `vrtPutShadedNgb` | 0x10011180 | stdcall | 2 | 20 | PARKAN.EXE, WALK3D.DLL |
| 30 | `vrtPutNgbWithShadow` | 0x10011670 | stdcall | 2 | 20 | — |
| 31 | `ngiProcessError` | 0x10009690 | stdcall | 1 | 145 | BSP32.DLL, LIGHT32.DLL, MRT32.DLL |
| 32 | `ngiGetSinCos` | 0x10016f40 | stdcall | 3 | 6 | — |
| 33 | `ngiSetNgbOrigin` | 0x10008990 | stdcall | 3 | 12 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 34 | `ngiShiftNgbOrigin` | 0x100089c0 | stdcall | 3 | 8 | PARKAN.EXE |
| 35 | `ngiGetNgbWidth` | 0x10008a90 | stdcall | 1 | 6 | WALK3D.DLL |
| 36 | `ngiGetNgbHeight` | 0x10008ab0 | stdcall | 1 | 6 | WALK3D.DLL |
| 37 | `ngiGetDibInfo` | 0x10008ad0 | stdcall | 2 | 25 | PINST.EXE |
| 38 | `ngiStrLength` | 0x10009260 | stdcall | 3 | 23 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 39 | `ngiSetPalette` | 0x10008cc0 | stdcall | 3 | 22 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 40 | `ngiFreeTexture` | 0x1000d9d0 | stdcall | 1 | 44 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 41 | `ngiSetPaletteEx` | 0x10008d00 | stdcall | 4 | 155 | — |
| 42 | `ngiFreeFadeTable` | 0x1000daf0 | stdcall | 1 | 11 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 43 | `ngiDeleteBspTree` | 0x1000dfd0 | stdcall | 1 | 5 | WALK3D.DLL |
| 44 | `ngiGetNgbPixel` | 0x100089e0 | stdcall | 3 | 40 | — |
| 45 | `ngiFree` | 0x1000dad0 | stdcall | 1 | 12 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 46 | `ngiGetMemSize` | 0x1000c7f0 | stdcall | 1 | 5 | — |
| 47 | `ngiFixedMemMaxBlock` | 0x1000c470 | cdecl |  | 8 | PARKAN.EXE |
| 48 | `ngiMmx` | 0x10009840 | stdcall | 1 | 83 | PARKAN.EXE, WALK3D.DLL |
| 49 | `ngiTuneDirectDraw` | 0x1000a040 | stdcall | 2 | 2092 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 50 | `ngiGetDirectDrawPtrs` | 0x1000c410 | stdcall | 2 | 7 | — |
| 51 | `ngiUnpack` | 0x1000c800 | stdcall | 1 | 7 | — |
| 52 | `ngiGetClocks` | 0x1000c430 | cdecl |  | 13 | WALK3D.DLL |
| 53 | `ngiPPro` | 0x10009960 | stdcall | 1 | 87 | PARKAN.EXE |
| 54 | `ngiAlloc` | 0x1000daa0 | stdcall | 1 | 13 | — |
| 55 | `ngiGetPalette` | 0x10009250 | cdecl |  | 2 | — |
| 56 | `ngiFreeBitmap` | 0x1000da60 | stdcall | 1 | 21 | — |
| 57 | `ngiMulDiv` | 0x10016f60 | stdcall | 3 | 4 | — |
| 58 | `ngiFastBlt` | 0x10015000 | stdcall | 5 | 175 | — |
| 59 | `ngiSetDebugOutput` | 0x10009600 | stdcall | 1 | 14 | PARKAN.EXE |
| 60 | `n3dClearBuffers` | 0x10001ff0 | stdcall | 4 | 181 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 61 | `n3dPutPixel` | 0x10001800 | stdcall | 5 | 60 | — |
| 62 | `n3dPrimitive` | 0x10002420 | stdcall | 6 | 99 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 63 | `n3dSetGranularity` | 0x10002890 | stdcall | 3 | 15 | WALK3D.DLL |
| 64 | `n3dSetSpanNum` | 0x10001070 | stdcall | 2 | 84 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 65 | `n3dSetMipmapSelector` | 0x10001160 | stdcall | 2 | 17 | WALK3D.DLL |
| 66 | `n3dGetWaterline` | 0x10001c50 | stdcall | 6 | 144 | WALK3D.DLL |
| 67 | `n3dSetMinTexturedArea` | 0x100011a0 | stdcall | 2 | 9 | WALK3D.DLL |
| 68 | `n3dWorldToScreen` | 0x10002210 | stdcall | 4 | 161 | WALK3D.DLL |
| 69 | `n3dSetLighting` | 0x100018c0 | stdcall | 2 | 14 | WALK3D.DLL |
| 70 | `bspInsertDot` | 0x1000dfe0 | stdcall | 5 | 23 | WALK3D.DLL |
| 71 | `bspRemoveDot` | 0x1000e020 | stdcall | 2 | 22 | WALK3D.DLL |
| 72 | `bspRemoveAll` | 0x1000e050 | stdcall | 1 | 5 | — |
| 73 | `bspBrowse` | 0x10008910 | stdcall | 4 | 11 | — |
| 80 | `rsOpenLib` | 0x1000c490 | stdcall | 2 | 294 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 81 | `rsCloseLib` | 0x1000d990 | stdcall | 1 | 22 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 82 | `rsLoad` | 0x1000c940 | stdcall | 2 | 165 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 83 | `rsLoadTexture` | 0x1000cde0 | stdcall | 3 | 284 | WALK3D.DLL |
| 84 | `rsGetInfo` | 0x1000cd30 | stdcall | 3 | 35 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 85 | `rsLibNum` | 0x1000cdd0 | stdcall | 1 | 3 | PARKAN.EXE, PINST.EXE |
| 86 | `rsSelect` | 0x1000d1b0 | stdcall | 2 | 30 | — |
| 87 | `rsThreadLoad` | 0x1000d380 | stdcall | 3 | 18 | — |
| 88 | `rsNumReady` | 0x1000d520 | stdcall | 1 | 35 | — |
| 89 | `rsThreadTerminate` | 0x1000d8c0 | stdcall | 1 | 72 | — |
| 90 | `rsState` | 0x1000d580 | stdcall | 2 | 18 | — |
| 91 | `rsRetrieve` | 0x1000d6a0 | stdcall | 4 | 49 | — |
| 92 | `rsModuleState` | 0x1000d660 | stdcall | 2 | 18 | — |
| 93 | `rsLoadMultiTexture` | 0x1000d170 | stdcall | 4 | 25 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 94 | `rsLoadFadeTable` | 0x10001590 | stdcall | 3 | 98 | PARKAN.EXE, PINST.EXE, WALK3D.DLL |
| 95 | `rsLoadBspTree` | 0x1000de50 | stdcall | 3 | 121 | WALK3D.DLL |
| 96 | `rsEmulateMedia` | 0x1000d370 | stdcall | 2 | 4 | — |
| 97 | `rsLoadBitmap` | 0x1000db20 | stdcall | 3 | 101 | — |
| 98 | `rsLoadBspTreeEx` | 0x1000dd80 | stdcall | 2 | 65 | WALK3D.DLL |
| 99 | `rsLoadPacked` | 0x1000c820 | stdcall | 2 | 46 | — |
| 100 | `rsGetPackMethod` | 0x1000cd90 | stdcall | 2 | 19 | — |
| 101 | `rsLoadFast` | 0x1000c8b0 | stdcall | 3 | 27 | — |
| 102 | `rsLoadByName` | 0x1000cd00 | stdcall | 2 | 11 | — |
| 103 | `rsFind` | 0x1000cbe0 | stdcall | 2 | 102 | WALK3D.DLL |
| 104 | `rsLoadWave` | 0x1000dc60 | stdcall | 4 | 93 | PARKAN.EXE, WALK3D.DLL |
| 110 | `vrtBrowsePvs` | 0x10008890 | stdcall | 5 | 27 | WALK3D.DLL |
| 111 | `vrtPutShadedDib` | 0x10013240 | stdcall | 2 | 23 | — |
| 112 | `vrtPutDibWithShadow` | 0x10013830 | stdcall | 2 | 23 | — |
| 140 | `ngiProfileStart` | 0x10016fa0 | cdecl |  | 1 | WALK3D.DLL |
| 141 | `ngiProfileEnd` | 0x10016fa0 | cdecl |  | 1 | WALK3D.DLL |
| 142 | `ngi3DHW` | 0x10009a90 | stdcall | 1 | 4 | — |
| 143 | `ngiFlipToGDI` | 0x1000c3e0 | cdecl |  | 7 | WALK3D.DLL |
| 144 | `ngiIsBackSurface` | 0x1000c3f0 | cdecl |  | 9 | LIGHT32.DLL |
| 160 | `n3dGetPortalClipRect` | 0x100086e0 | stdcall | 8 | 113 | — |
| 161 | `n3dSetObjectPos` | 0x10001900 | stdcall | 2 | 107 | — |
| 162 | `n3dObjectToWorld` | 0x10001a60 | stdcall | 4 | 75 | — |
| 163 | `n3dWorldToObject` | 0x10001b60 | stdcall | 4 | 76 | — |
| 164 | `n3dEndScene` | 0x10008840 | stdcall | 2 | 2 | — |
