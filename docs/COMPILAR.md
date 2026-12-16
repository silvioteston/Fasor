# Compilar o Fasor

Requer CMake 3.21+, um compilador C++20 e Git. As bibliotecas são baixadas pelo CMake.
Python 3 é usado só no simulador e nos testes.

No Linux, instale também o `pkg-config` e os cabeçalhos gráficos (Debian e Ubuntu):

```
sudo apt install pkg-config libgl-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libwayland-dev libxkbcommon-dev
```

Windows, no "Developer PowerShell" do Visual Studio 2022:

```
cmake -S . -B build-win -G "Visual Studio 17 2022" -A x64
cmake --build build-win --config Release
ctest --test-dir build-win -C Release --output-on-failure
```

Linux:

```
cmake -S . -B build-linux
cmake --build build-linux -j$(nproc)
ctest --test-dir build-linux --output-on-failure
```

A versão (`0.3.12`) é montada sozinha a cada compilação: o último número é o de commits. Ela aparece em **Sobre**, com
o commit usado. "Com alterações locais" indica que havia mudanças fora do commit: para distribuir, compile sem elas.

O `fasor.exe` sai em `build-win\Release`, com a pasta `mapas` ao lado.

## Pacote para distribuir

Com tudo no commit, monte em uma pasta só para isso. O resultado sai em `build-pacote\pacotes`: um `.zip` com o programa, os mapas, o
`LEIA-ME.txt` e as licenças das bibliotecas, sem nenhum dado de uso.

```
cmake -S . -B build-pacote -G "Visual Studio 17 2022" -A x64 -DFASOR_TESTES=OFF
cmake --build build-pacote --config Release --target pacote
```

No Linux, sem o `-G` e o `-A`, sai um `.tar.gz`. Ele só abre em sistemas com a glibc igual ou mais nova que a 2.38 (Ubuntu 24.04,
Debian 13), se compilado no Ubuntu 24.04.

Uma tag `v` seguida da versão (por exemplo, `v0.10.20`) enviada ao GitHub faz o mesmo no Actions, nos dois sistemas, e cria a Release com
os pacotes: veja [release.yml](../.github/workflows/release.yml). A tag precisa ser igual à versão do commit.

## Ler um medidor pela linha de comando

```
build-win\Release\fasor-cli.exe --mapa mapas\cck.yaml --host 192.168.0.10 --unit 1
```

`--leituras 0 --intervalo 5` lê continuamente, a cada 5 s.

Sem equipamento, use o simulador em outro terminal:

```
python tools/simulador_cck.py --porta 5020
build-win\Release\fasor-cli.exe --mapa mapas\cck.yaml --host 127.0.0.1 --porta 5020
```

Para calcular a leitura em uma data passada, pela memória de massa de um CCK, acrescente `--memoria "01/12/2026 00:00"`. No
simulador, ela é ligada com `--porta-memoria 5003 --rtc 40`.

Para simular um Kron ou Embrasul, use `tools/simulador_outros.py --modelo konect` (ou `konect-rw`, `mult-k`, `embrasul`).
