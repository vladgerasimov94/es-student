#pragma once

#include "stdio-text-protocol/stdio-text-protocol.h"

void api_handle(const command_t *command);

// вывод готовой осциллограммы после завершения обеих задач
void api_scope_handle(void);
