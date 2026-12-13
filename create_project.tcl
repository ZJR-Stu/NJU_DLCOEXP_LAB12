set project_dir [file normalize [file dirname [info script]]]
set project_file [file join $project_dir lab12.xpr]
if {[current_project -quiet] eq ""} {
    if {[file exists $project_file]} {
        open_project $project_file
    } else {
        create_project lab12 $project_dir -part xc7a100tcsg324-1
    }
} elseif {[file normalize [get_property DIRECTORY [current_project]]] ne $project_dir || [get_property NAME [current_project]] ne "lab12"} {
    error "Open lab12 or close the current project first"
}
set_property target_language Verilog [current_project]
set sources [glob [file join $project_dir board *.v]]
foreach group {cpu soc keyboard vga audio} {
    lappend sources {*}[glob [file join $project_dir rtl $group *.v]]
}
lappend sources [file join $project_dir rtl vga font.mem]
foreach item {program.mem data.mem} {
    lappend sources [file join $project_dir firmware $item]
}
set tests [glob [file join $project_dir sim *.v]]
foreach {fileset paths} [list sources_1 $sources sim_1 $tests constrs_1 [list [file join $project_dir lab12.xdc]]] {
    foreach path $paths {
        set path [file normalize $path]
        if {![file exists $path]} {error "Missing project source: $path"}
        if {![llength [get_files -quiet -of_objects [get_filesets $fileset] $path]]} {
            add_files -fileset $fileset -norecurse $path
        }
    }
}
foreach {fileset top} {sources_1 lab12_top sim_1 lab12_top_test} {
    set_property top $top [get_filesets $fileset]
    set_property top_auto_set false [get_filesets $fileset]
    update_compile_order -fileset $fileset
}
set_property xsim.simulate.runtime 0ns [get_filesets sim_1]
