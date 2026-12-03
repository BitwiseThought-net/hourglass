# Turns kernels.cl into a C++ source file holding the text (in chunks, because
# some compilers limit the length of a single string literal).
# Usage: cmake -DINPUT=kernels.cl -DOUTPUT=kernels_embedded.cpp -P embed_kernels.cmake
file(READ "${INPUT}" CONTENT)
string(LENGTH "${CONTENT}" LEN)
set(OUT "// Generated from kernels.cl by cmake/embed_kernels.cmake.  Do not edit.\nnamespace hg {\nconst char* kernel_source() {\n  static const char* const text =\n")
set(POS 0)
while(POS LESS LEN)
  string(SUBSTRING "${CONTENT}" ${POS} 6000 CHUNK)
  string(APPEND OUT "R\"CLC(${CHUNK})CLC\"\n")
  math(EXPR POS "${POS}+6000")
endwhile()
string(APPEND OUT "      ;\n  return text;\n}\n}  // namespace hg\n")
file(WRITE "${OUTPUT}" "${OUT}")
