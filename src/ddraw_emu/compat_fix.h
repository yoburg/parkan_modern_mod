#ifndef PARKAN_COMPAT_FIX_H
#define PARKAN_COMPAT_FIX_H

/*
 * Тихо проверяет ветки AppCompatFlags\Layers (HKCU и HKLM, 64/32-bit)
 * для текущего PARKAN.EXE на наличие конфликтующих флагов совместимости
 * (640X480, 256COLOR, DWM8And16BitMitigation, WIN98 и т.п.).
 * Без показа диалогов и запросов UAC очищает доступные записи (HKCU/админ)
 * и, если HKLM-запись остаётся заблокированной правами, бесшовно
 * перезапускает игру через скрытый hardlink _PARKAN_RUN.EXE в той же папке.
 */
void compat_fix_check_and_prompt(void);

#endif /* PARKAN_COMPAT_FIX_H */
