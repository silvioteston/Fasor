# Fasor

Leitor portátil de multimedidores de energia via Modbus TCP, para Windows e Linux. Sem instalador.

**Em desenvolvimento.** Hoje o projeto tem a leitura dos CCK7550 e CCK7200 pela linha de comando.
A interface gráfica é a próxima etapa: veja o [plano](PLANO.md).

## Compilar

Requer CMake 3.21+, um compilador C++20 e Git. As bibliotecas são baixadas pelo CMake.
Python 3 é usado só no simulador e nos testes.

Windows, no "Developer PowerShell" do Visual Studio 2022:

```
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64
cmake --build build-win --config Release
ctest --test-dir build-win -C Release --output-on-failure
```

Linux:

```
cmake -S . -B build-linux
cmake --build build-linux
ctest --test-dir build-linux --output-on-failure
```

## Ler um medidor

```
build-win\Release\fasor-cli.exe --mapa mapas\cck.yaml --host 192.168.0.10 --unit 1 --rtc 1 --rtp 1
```

`--leituras 0 --intervalo 5` lê continuamente, a cada 5 s. O Fasor só lê: nunca grava no medidor.

Sem equipamento, use o simulador em outro terminal:

```
python tools/simulador_cck.py --porta 5020
build-win\Release\fasor-cli.exe --mapa mapas\cck.yaml --host 127.0.0.1 --porta 5020
```

## Outros medidores

Cada marca tem um arquivo em `mapas/`. O formato está explicado em [mapas/cck.yaml](mapas/cck.yaml).
