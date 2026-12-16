# Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
# SPDX-License-Identifier: GPL-3.0-only

# Monta o pacote para distribuir: Fasor-<versão>-<sistema>-x64.zip ou .tar.gz, com a pasta Fasor dentro.
# Uso: cmake --build <build> --config Release --target pacote
# Só empacota código que está no commit. Para experimentar antes, defina a variável de ambiente FASOR_PACOTE_TESTE=1.

file(STRINGS ${VERSAO_H} LINHAS REGEX "^#define FASOR_(VERSAO|ALTERADO) ")
string(REGEX MATCH "FASOR_VERSAO \"([^\"]+)\"" _ "${LINHAS}")
set(VERSAO ${CMAKE_MATCH_1})
if(NOT VERSAO)
    message(FATAL_ERROR "Versão não encontrada em ${VERSAO_H}")
endif()
set(SUFIXO "")
if(NOT LINHAS MATCHES "FASOR_ALTERADO false" OR VERSAO MATCHES "\\.0$")
    if(NOT DEFINED ENV{FASOR_PACOTE_TESTE})
        message(FATAL_ERROR "Há mudanças fora do commit, ou não há dados do Git. Faça o commit antes de montar o pacote")
    endif()
    set(SUFIXO "-teste")
endif()

# Pasta nova a cada vez, para não levar nada de uma montagem anterior
set(PASTA ${SAIDA}/montagem/Fasor)
file(REMOVE_RECURSE ${PASTA})
file(COPY ${EXECUTAVEL} DESTINATION ${PASTA})
file(COPY ${FONTES}/mapas DESTINATION ${PASTA} FILE_PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
     DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
file(READ ${FONTES}/recursos/LEIA-ME.txt LEIA_ME)
file(COPY_FILE ${FONTES}/LICENSE ${PASTA}/LICENSE.txt)
set(LICENCAS "O Fasor é software livre, sob a GNU General Public License, versão 3 (arquivo LICENSE.txt), sem nenhuma garantia.
Copyright (C) 2026 Silvio Teston. Código-fonte: https://github.com/silvioteston/Fasor

Ele usa as bibliotecas abaixo, cada uma com a sua licença.\n")
foreach(ITEM "Dear ImGui=${IMGUI}/LICENSE.txt" "ImPlot=${IMPLOT}/LICENSE" "GLFW=${GLFW}/LICENSE.md" "yaml-cpp=${YAML}/LICENSE"
             "Fonte Roboto, do Google=${FONTES}/recursos/licencas/Apache-2.0.txt")
    string(REGEX MATCH "^([^=]+)=(.+)$" _ "${ITEM}")
    set(NOME ${CMAKE_MATCH_1})
    file(READ ${CMAKE_MATCH_2} TEXTO)
    string(APPEND LICENCAS "\n\n==== ${NOME} ====\n\n${TEXTO}")
endforeach()
string(APPEND LICENCAS "\n\n==== SQLite ====\n\nDomínio público: https://www.sqlite.org/copyright.html\n")
if(WINDOWS)
    set(FIM CRLF)
    set(ARQUIVO Fasor-${VERSAO}${SUFIXO}-windows-x64.zip)
    set(FORMATO cf ${SAIDA}/${ARQUIVO} --format=zip)
else()
    set(FIM LF)
    set(ARQUIVO Fasor-${VERSAO}${SUFIXO}-linux-x64.tar.gz)
    set(FORMATO czf ${SAIDA}/${ARQUIVO})
endif()
string(REPLACE "\r" "" LEIA_ME "${LEIA_ME}")
string(REPLACE "\r" "" LICENCAS "${LICENCAS}")
file(CONFIGURE OUTPUT ${PASTA}/LEIA-ME.txt CONTENT "${LEIA_ME}" @ONLY NEWLINE_STYLE ${FIM})
file(CONFIGURE OUTPUT ${PASTA}/LICENCAS.txt CONTENT "${LICENCAS}" @ONLY NEWLINE_STYLE ${FIM})

execute_process(COMMAND ${CMAKE_COMMAND} -E tar ${FORMATO} Fasor WORKING_DIRECTORY ${SAIDA}/montagem RESULT_VARIABLE ERRO)
if(ERRO)
    message(FATAL_ERROR "Não foi possível criar ${ARQUIVO}")
endif()
message(STATUS "Pacote: ${SAIDA}/${ARQUIVO}")
