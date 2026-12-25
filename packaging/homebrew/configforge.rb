# The Homebrew formula (M-22, D-183). `url` and `sha256` name the last
# release; CI builds it from the checkout, as `--HEAD`, in a tap of its own.
class Configforge < Formula
  desc "Configuration whose every value can say why it is what it is"
  homepage "https://github.com/develooper1994/configforge"
  url "https://github.com/develooper1994/configforge/archive/refs/tags/v2.4.0.tar.gz"
  sha256 "b4d514b4c3cbc86badfc0094bc96adf26028c2fe1c03a17d045713f502cd9f3f"
  license "Zlib"
  head "https://github.com/develooper1994/configforge.git", branch: "main"

  depends_on "cmake" => [:build, :test]

  def install
    system "cmake", "-S", ".", "-B", "build", "-DCF_BUILD_TESTING=OFF",
           "-DCF_BUILD_EXAMPLES=OFF", *std_cmake_args
    system "cmake", "--build", "build"
    system "cmake", "--install", "build"
    pkgshare.install "tests/consumer/consumer.c"
  end

  test do
    (testpath/"CMakeLists.txt").write <<~CMAKE
      cmake_minimum_required(VERSION 3.10)
      project(consumer C)
      find_package(ConfigForge CONFIG REQUIRED)
      add_executable(consumer consumer.c)
      target_link_libraries(consumer ConfigForge::configforge)
    CMAKE
    cp pkgshare/"consumer.c", testpath
    system "cmake", "-S", ".", "-B", "build", "-DCMAKE_PREFIX_PATH=#{prefix}"
    system "cmake", "--build", "build"
    system "./build/consumer"
  end
end
