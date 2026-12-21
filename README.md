# Xbox 360 Dashboard

Dashboard homebrew para Xbox 360 RGH/JTAG, em C17, usando [xenosworks/xsdk](https://github.com/xenosworks/xsdk).

## Primeiro marco
Estrutura inicial do título, inicialização da GPU/display, apresentação contínua e saída pelo botão Back. A interface de biblioteca, navegação, capas e lançamento de XEX virão após validar a primeira compilação remota.

## Build
O GitHub Actions prepara o toolchain oficial `powerpc-xsdk-elf`, compila xsdk e gera `xbox360_dashboard.xex`. O build local, se desejado, segue o template CMake do xsdk:

```sh
cmake -S . -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE="$PWD/xsdk/cmake/xsdk.cmake" -DXSDK_TOOLCHAIN="$HOME/xsdk-gcc" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build
```

## Lista de jogos
`games.txt` documenta o formato `Nome|caminho do XEX|cor RRGGBB`; a leitura e o lançamento serão implementados em seguida.
