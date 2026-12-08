#pragma once

#include <stdbool.h>

// запускает стандартный ввод-вывод и настраивает выводы
void platform_init(void);

void platform_led_set(bool on);

// подаёт 3,3 В или ноль на вывод заряда RC-цепи, GP22
void platform_charge_set(bool on);

// нажата ли кнопка сейчас, без подавления дребезга
bool platform_button_read(void);

// напряжение на входе АЦП, выводе GP26, в вольтах
float platform_voltage_read(void);

// температура кристалла по встроенному датчику, градусы Цельсия
float platform_temp_read(void);
