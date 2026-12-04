#ifndef ZVP_I18N_H
#define ZVP_I18N_H

#if defined(ZVP_LANG_VI) && defined(ZVP_LANG_EN)
#error "Select a single UI language"
#elif defined(ZVP_LANG_VI)
#define ZVP_TR(zh, en, vi) (vi)
#elif defined(ZVP_LANG_EN)
#define ZVP_TR(zh, en, vi) (en)
#else
#define ZVP_TR(zh, en, vi) (zh)
#endif

#endif /* ZVP_I18N_H */
