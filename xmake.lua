add_rules("mode.debug", "mode.release")

target("winkits")
    set_kind("binary")
    set_languages("cxx17")
    add_files("src/*.cpp")
    add_includedirs("include", {public = true})
