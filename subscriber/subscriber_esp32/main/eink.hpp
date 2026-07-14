#pragma once

void eink_setup();
void eink_boot();
void eink_display(const unsigned char *buffer);
void eink_write_image(const unsigned char* buffer);
void eink_write_old_image(const unsigned char* buffer);
void eink_display_fast();
void eink_shutdown();
