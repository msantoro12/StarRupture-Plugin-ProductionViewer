// Tests the save hand-off (FileWriter) without the game. From a developer prompt:
//   cl /nologo /std:c++20 /EHsc /W4 Tests\file_writer_test.cpp /Fe:file_writer_test.exe && file_writer_test.exe
// Works only in a folder of its own under the temporary directory.

#include "../ProductionViewer/Plugin Core/Storage/production_file_writer.h"

#include <chrono>
#include <cstdio>
#include <iterator>

namespace fs = std::filesystem;
using ProductionViewer::FileWriter;

static int g_failures = 0;
#define CHECK(x) do { if (!(x)) { ++g_failures; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static std::string Read(const fs::path& path)
{
	std::ifstream file(path);
	return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

int main()
{
	const fs::path dir = fs::temp_directory_path() / ("pv_file_writer_test_" + std::to_string(GetCurrentProcessId()));
	fs::create_directories(dir);
	const std::string target = (dir / "Session.json").string();
	int failures = 0;
	const auto failed = [&failures](const std::string&) { ++failures; };

	{
		FileWriter writer;

		// Wait returns only once the file is complete.
		writer.Write(target, [] { std::this_thread::sleep_for(std::chrono::milliseconds(100)); return std::string("one"); }, failed);
		writer.Wait();
		CHECK(Read(target) == "one");
		CHECK(!fs::exists(target + ".tmp"));

		// Writes land in order: the later one wins.
		writer.Write(target, [] { std::this_thread::sleep_for(std::chrono::milliseconds(50)); return std::string("two"); }, failed);
		writer.Write(target, [] { return std::string("three"); }, failed);
		writer.Wait();
		CHECK(Read(target) == "three");

		// The text is produced off the calling thread.
		std::thread::id producedOn;
		writer.Write(target, [&producedOn] { producedOn = std::this_thread::get_id(); return std::string("four"); }, failed);
		writer.Wait();
		CHECK(producedOn != std::this_thread::get_id());

		// A write that fails part way leaves the old file as it was.
		writer.Write(target, []() -> std::string { throw 1; }, failed);
		writer.Wait();
		CHECK(failures == 1);
		CHECK(Read(target) == "four");
		CHECK(!fs::exists(target + ".tmp"));

		// A folder that is not there is reported, not thrown.
		writer.Write((dir / "missing" / "Session.json").string(), [] { return std::string("x"); }, failed);
		writer.Wait();
		CHECK(failures == 2);

		// Waiting with nothing running is harmless.
		writer.Wait();
	}

	std::error_code ec;
	fs::remove_all(dir, ec);

	std::printf(g_failures ? "%d check(s) failed\n" : "All file writer checks passed\n", g_failures);
	return g_failures ? 1 : 0;
}
