# Copyright (C) 2026 Silvio Teston <silvioteston@gmail.com>
# SPDX-License-Identifier: GPL-3.0-only

# Roda a cada compilação e gera Versao.h a partir do Git.
# Uso: cmake -DBASE=0.3 -DFONTES=<repo> -DGIT=<git> -DSAIDA=<Versao.h> -P Versao.cmake
# A versão é BASE.N, em que N é o número de commits: cresce sozinha e é igual em qualquer computador.

set(N 0)
set(COMMIT "")
set(DATA "")
set(ALTERADO false)

function(git saida)
    execute_process(COMMAND ${GIT} --no-optional-locks -c core.fileMode=false ${ARGN}
        WORKING_DIRECTORY ${FONTES} OUTPUT_VARIABLE texto ERROR_QUIET RESULT_VARIABLE erro
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(erro)
        set(texto "")
    endif()
    set(${saida} "${texto}" PARENT_SCOPE)
endfunction()

# Só vale o repositório do próprio Fasor, e não um que contenha a pasta por acaso.
if(GIT AND EXISTS ${FONTES}/.git)
    git(COMMIT rev-parse --short=7 HEAD)
    if(COMMIT)
        git(N rev-list --count HEAD)
        git(DATA log -1 --format=%cd --date=format:%d/%m/%Y)
        git(MUDANCAS status --porcelain)
        if(NOT MUDANCAS STREQUAL "")
            set(ALTERADO true)
        endif()
    endif()
endif()
if(NOT COMMIT)
    message(WARNING "Sem dados do Git: a versão será ${BASE}.0, sem commit")
endif()

string(REPLACE "." "," BASE_RC ${BASE})
# file(CONFIGURE) só regrava se o conteúdo mudou, então não força recompilar à toa.
file(CONFIGURE OUTPUT ${SAIDA} @ONLY CONTENT [[// Gerado por cmake/Versao.cmake. Não editar.
#pragma once
#define FASOR_VERSAO "@BASE@.@N@"
#define FASOR_VERSAO_RC @BASE_RC@,@N@,0
#define FASOR_COMMIT "@COMMIT@"
#define FASOR_COMMIT_DATA "@DATA@"
#define FASOR_ALTERADO @ALTERADO@
]])
