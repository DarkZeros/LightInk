set(includedirs
    Adafruit-GFX-Library/src
    Adafruit_BusIO
)

set(requires
)

set(privrequires 
    arduino-esp32
)

set(srcs 
    Adafruit-GFX-Library/src/Adafruit_GFX.cpp
    Adafruit-GFX-Library/src/Adafruit_GrayOLED.cpp
    Adafruit-GFX-Library/src/Adafruit_SPITFT.cpp
    Adafruit-GFX-Library/src/glcdfont.c
)

idf_component_register(SRCS ${srcs} INCLUDE_DIRS ${includedirs} REQUIRES ${requires} PRIV_REQUIRES ${privrequires})
