# ctest helper: copy the d.ts + tsconfig template + smoke.ts to WORK and run tsc over them.
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
file(COPY "${ROOT}/bindings/quickjs/drawgui.d.ts" "${ROOT}/bindings/quickjs/dg.d.ts" "${ROOT}/bindings/quickjs/jsx-runtime.d.ts" "${ROOT}/bindings/quickjs/js/reactive.d.ts"
     "${ROOT}/bindings/quickjs/types-test/smoke.ts" DESTINATION "${WORK}")
file(COPY_FILE "${ROOT}/bindings/quickjs/tsconfig.template.json" "${WORK}/tsconfig.json")
execute_process(COMMAND "${NPX}" -y -p typescript tsc -p . WORKING_DIRECTORY "${WORK}"
                RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "tsc failed:\n${out}${err}")
endif()
