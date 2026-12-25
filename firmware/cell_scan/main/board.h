#pragma once
#ifdef __cplusplus
extern "C" {
#endif

/* High power rail (the radio and flash writes need it), every load of the watch off. First thing after boot */
void board_init(void);

#ifdef __cplusplus
}
#endif
