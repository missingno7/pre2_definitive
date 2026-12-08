add_library(pre2-core INTERFACE)
target_include_directories(pre2-core INTERFACE ${PRE2_SRC})
target_compile_features(pre2-core INTERFACE cxx_std_20)
