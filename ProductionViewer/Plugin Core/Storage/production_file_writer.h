#pragma once

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

namespace ProductionViewer
{
	// Writes one file at a time away from the caller's thread. The text goes to
	// a temporary file that then replaces the target, so the target is always
	// either the old file or the new one. Nothing here touches the game. The
	// caller serialises access, and calls Wait before the DLL can unload.
	class FileWriter
	{
	public:
		using Producer = std::function<std::string()>;          // runs on the writing thread
		using Failed   = std::function<void(const std::string& path)>;

		FileWriter() = default;
		FileWriter(const FileWriter&) = delete;
		FileWriter& operator=(const FileWriter&) = delete;

		// Only reached with a thread still held when the process exits without
		// a Wait, where joining is not safe.
		~FileWriter()
		{
			if (m_thread.joinable())
				m_thread.detach();
		}

		// Writes in the background, after any write still running.
		void Write(std::string path, Producer text, Failed failed)
		{
			Wait();
			// Shared, so handing the job to the thread does not copy what the
			// producer holds, and the job is still whole if no thread starts.
			auto job = [path = std::move(path), text = std::make_shared<const Producer>(std::move(text)), failed = std::move(failed)]
			{
				WriteNow(path, *text, failed);
			};
			try
			{
				m_thread = std::thread(job);
			}
			catch (const std::system_error&)
			{
				job();
			}
		}

		// Returns once no write is running.
		void Wait()
		{
			if (m_thread.joinable())
				m_thread.join();
		}

		// The write itself, on the calling thread.
		static void WriteNow(const std::string& path, const Producer& text, const Failed& failed)
		{
			bool written = false;
			try
			{
				const std::filesystem::path target(path);
				const std::filesystem::path temp(path + ".tmp");

				std::ofstream file(temp);
				if (file.is_open())
				{
					try
					{
						file << text();
					}
					catch (...)
					{
						file.close();
						DeleteFileW(temp.c_str());
						throw;
					}
					file.close();
					written = !file.fail()
						&& MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
					if (!written)
						DeleteFileW(temp.c_str());
				}
			}
			catch (...)
			{
				written = false;
			}

			if (!written && failed)
				failed(path);
		}

	private:
		std::thread m_thread;
	};
}
