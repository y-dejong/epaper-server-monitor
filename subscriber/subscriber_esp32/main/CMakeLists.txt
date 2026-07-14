idf_component_register(SRCS "subscriber.c" "geometry.c" "eink.cpp"
                    INCLUDE_DIRS ".")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers -Wno-pointer-arith)
