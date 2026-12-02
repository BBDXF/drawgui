# Runs drawgui_qjs on tiny scripts and checks its real exit code for each.
# -DQJS=<drawgui_qjs> -DDIR=<this tests directory>
function(expect_code script want)
  execute_process(COMMAND "${QJS}" "${DIR}/exit/${script}"
    RESULT_VARIABLE got OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT got EQUAL want)
    message(FATAL_ERROR "${script}: exit code ${got}, expected ${want}\nstdout: ${out}\nstderr: ${err}")
  endif()
  message(STATUS "${script}: exit ${got} (as expected)")
endfunction()

expect_code(ok.js 0)
expect_code(handled_reject.js 0)
expect_code(quit7.js 7)
expect_code(throw.js 1)
expect_code(reject.js 1)
expect_code(timer_throw.js 1)
expect_code(does_not_exist.js 2)
