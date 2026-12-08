# Original project files / Файли оригінального проєкту

These are the files of the original open-source project “Mini Heating Plate — USB PD — 8051 MCU — Multi-level Menu”,
taken from its English-translated archive (`Mini_Heating_Plate_English.7z`). They are kept **unchanged**, as a reference.
None of them is used to build this firmware.

Тут лежать файли оригінального відкритого проєкту «Mini Heating Plate — USB PD — 8051 MCU — Multi-level Menu» з його
англомовного архіву (`Mini_Heating_Plate_English.7z`). Вони збережені **без змін**, для довідки. Для збірки цієї
прошивки жоден із них не використовується.

## firmware-keil/

The original firmware: a Keil µVision C51 project (`HeatingPlate-PD.uvproj`) with C sources, the STC headers,
the Keil build output (`Objects/`, `Listings/`) and the author's `.bak` copies.

- `main.c`: UI pages, buttons, PID and temperature conversion. The conversion uses a cubic polynomial with coefficients p1…p4.
- `oled.c`, `oledfont.h`, `bmp.h`: SSD1306 driver, fonts, bitmaps.
- `ADC.c`, `EEPROM.c`, `timer0.c`: peripherals.
- `config.h`: `MAIN_Fosc` = 33.1776 MHz.

Оригінальна прошивка: проєкт Keil µVision C51 (`HeatingPlate-PD.uvproj`) з вихідним кодом на C, заголовками STC,
результатами збірки Keil (`Objects/`, `Listings/`) і копіями `.bak` від автора.

- `main.c`: сторінки інтерфейсу, кнопки, PID і перерахунок температури. Перерахунок іде через кубічний поліном із коефіцієнтами p1…p4.
- `oled.c`, `oledfont.h`, `bmp.h`: драйвер SSD1306, шрифти, картинки.
- `ADC.c`, `EEPROM.c`, `timer0.c`: периферія.
- `config.h`: `MAIN_Fosc` = 33,1776 МГц.

## factory-firmware/

`HeatingPlate-PD-Fixing-frequent-temperature-jumps.hex` is the original author's firmware, in the version that fixes
frequent temperature jumps. It has not been tested on the purple-PCB G3061. The Keil project is set to 33.1776 MHz,
so it is presumably flashed with `stcgal -P stc8d -t 33177 …`.

`HeatingPlate-PD-Fixing-frequent-temperature-jumps.hex` — прошивка оригінального автора у версії з виправленням
частих стрибків температури. На G3061 з фіолетовою платою її не перевіряли. Проєкт Keil налаштовано на 33,1776 МГц,
тож шиють її, найімовірніше, з `stcgal -P stc8d -t 33177 …`.

## hardware-altium/

Altium Designer projects (`.schdoc` schematics, `.pcbdoc` boards):

- `Control Board/`: MCU, PD, OLED, buttons.
- `Heating Board/`: heater PCB.
- `Thermal Insulation Board/`: thermal insulation board.
- `Bottom and Top Boards/`: bottom and top boards.

Проєкти Altium Designer (схеми `.schdoc`, плати `.pcbdoc`):

- `Control Board/`: плата керування (мікроконтролер, PD, OLED, кнопки).
- `Heating Board/`: нагрівальна плата.
- `Thermal Insulation Board/`: теплоізоляційна плата.
- `Bottom and Top Boards/`: нижня й верхня плати.

## 3d-print/

`Middle Frame.STL` is the case middle frame and `Button.stl` is the button.

`Middle Frame.STL` — середня рамка корпусу, `Button.stl` — кнопка.

## ui-images/

The original 1-bit UI bitmaps (BMP) and Photoshop sources (`Main Page.psd`, `Progress Bar.psd`, `Discarded Design.psd`).
`_index.TXT` is the author's index of the images.

Оригінальні однобітні картинки інтерфейсу (BMP) і вихідники Photoshop (`Main Page.psd`, `Progress Bar.psd`,
`Discarded Design.psd`). `_index.TXT` — авторський перелік картинок.
