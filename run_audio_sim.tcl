# Vivado xsim smoke test for the integrated audio UI (uses final firmware mem files).
set dir [file normalize [file dirname [info script]]]
source [file join $dir create_project.tcl]
set_property top audio_top_test [get_filesets sim_1]
set_property top_auto_set false [get_filesets sim_1]
update_compile_order -fileset sim_1
launch_simulation
run all
close_sim
set logfile [file join $dir lab12.sim sim_1 behav xsim simulate.log]
set fp [open $logfile]
set logtext [read $fp]
close $fp
if {[string first "PASS audio_top_test" $logtext] < 0} {error "Audio RTL test failed; see $logfile"}
