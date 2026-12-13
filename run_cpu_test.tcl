# Run the RV32M unit test with a standalone xsim invocation.
# Usage: vivado -mode batch -source run_cpu_test.tcl
# Prints PASS rv32im_test on success, then RV32IM_PASS.
set dir [file normalize [file dirname [info script]]]
set work [file join $dir lab12.cpu]
file mkdir $work
cd $work
if {[catch {
    exec xvlog --nolog [file join $dir rtl/cpu/rv32ip.v] [file join $dir sim/rv32im_test.v] 2>@1
    exec xelab --nolog -debug typical rv32im_test -s rv32im_sim 2>@1
    set log [exec xsim --nolog rv32im_sim -runall 2>@1]
    puts $log
    if {[string first "PASS rv32im_test" $log] < 0} { error "RV32M test failed" }
} msg]} {
    puts $msg
    error "RV32M test failed"
}
puts "RV32IM_PASS"
