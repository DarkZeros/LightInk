/* The radio writes its samples over 0x3ffe8000-0x3fff8000, 0x400a8000-0x400b8000 for instructions: nothing static there */
ASSERT(_iram_end <= 0x400a8000, "code in the capture memory")
ASSERT(_bss_end <= 0x3ffe8000 && _data_end <= 0x3ffe8000, "data in the capture memory")
