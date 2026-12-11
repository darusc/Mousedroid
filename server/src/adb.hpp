#ifndef ADB_HPP
#define ADB_HPP

#ifdef _WIN32

#include <windows.h>
#include <string>

#include "logger.h"

namespace adb
{
	/*
	* Get the local directory of the program
	*/
	inline std::string dir()
	{
		char buffer[MAX_PATH];
		GetModuleFileNameA(NULL, buffer, MAX_PATH);

		std::string path(buffer);
		return path.substr(0, path.find_last_of("\\/"));
	}

	/*
	* Get the (quoted) command used to invoke adb.
	* Prefers the bundled <app_dir>\adb\adb.exe (release layout), then
	* <app_dir>\adb.exe, and finally falls back to adb from PATH.
	*/
	inline std::string exe()
	{
		std::string base = dir();
		const std::string candidates[] = { base + "\\adb\\adb.exe", base + "\\adb.exe" };

		for (const auto& candidate : candidates)
		{
			DWORD attrs = GetFileAttributesA(candidate.c_str());
			if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY))
				return "\"" + candidate + "\"";
		}

		return "adb";
	}

	/*
	* Run an adb command in a hidden process (no console window flashing)
	* and wait for it to finish. stdout and stderr are captured into output
	* when it is given. Returns the exit code, or -1 if adb could not be run
	* or did not finish within timeoutMs.
	*/
	inline int run(const std::string& args, std::string* output = nullptr, DWORD timeoutMs = 15000)
	{
		SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
		HANDLE readPipe = NULL, writePipe = NULL;
		if (!CreatePipe(&readPipe, &writePipe, &sa, 0))
			return -1;
		SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

		STARTUPINFOA si = { sizeof(si) };
		si.dwFlags = STARTF_USESTDHANDLES;
		si.hStdInput = NULL;
		si.hStdOutput = writePipe;
		si.hStdError = writePipe;

		PROCESS_INFORMATION pi = {};
		std::string commandLine = exe() + " " + args;

		BOOL created = CreateProcessA(NULL, &commandLine[0], NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
		CloseHandle(writePipe);
		if (!created)
		{
			CloseHandle(readPipe);
			return -1;
		}

		// Read until adb closes its end of the pipe. If adb starts a server
		// the server inherits the pipe too, so stop reading once adb itself exits.
		std::string captured;
		char buffer[512];
		ULONGLONG deadline = GetTickCount64() + timeoutMs;
		bool timedOut = false;
		while (true)
		{
			DWORD available = 0;
			if (!PeekNamedPipe(readPipe, NULL, 0, NULL, &available, NULL))
				break;

			if (available > 0)
			{
				DWORD bytesRead = 0;
				if (!ReadFile(readPipe, buffer, sizeof(buffer), &bytesRead, NULL) || bytesRead == 0)
					break;
				captured.append(buffer, bytesRead);
				continue;
			}

			if (WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0)
				break;

			if (GetTickCount64() > deadline)
			{
				timedOut = true;
				TerminateProcess(pi.hProcess, 1);
				break;
			}

			Sleep(20);
		}
		CloseHandle(readPipe);

		WaitForSingleObject(pi.hProcess, 2000);
		DWORD exitCode = 1;
		GetExitCodeProcess(pi.hProcess, &exitCode);
		CloseHandle(pi.hProcess);
		CloseHandle(pi.hThread);

		if (output)
			*output = captured;

		return timedOut ? -1 : static_cast<int>(exitCode);
	}

	/*
	* Create the reverse tunnel without logging.
	* adb reverse tcp:<port> tcp:<port>
	*/
	inline bool reverse(int port)
	{
		return run("reverse tcp:" + std::to_string(port) + " tcp:" + std::to_string(port)) == 0;
	}

	/*
	* Check whether the reverse tunnel for the given port still exists.
	* The tunnel is dropped by adb whenever the device's USB connection resets.
	*/
	inline bool isReversed(int port)
	{
		std::string output;
		if (run("reverse --list", &output) != 0)
			return false;

		std::string entry = "tcp:" + std::to_string(port) + " tcp:" + std::to_string(port);
		return output.find(entry) != std::string::npos;
	}

	/*
	* Reverse the given tcp port.
	* adb reverse tcp:<port> tcp:<port>
	*/
	inline bool start(int port)
	{
		if (reverse(port))
		{
			LOG("[ADB:", port, "] Started");
			return true;
		}
		else
		{
			LOG("[ADB:", port, "] Failed to start");
			return false;
		}
	}

	/*
	* Removes the reversed given tcp port.
	* adb reverse --remove tcp:<port>
	*/
	inline bool kill(int port)
	{
		// Sometimes without kill-server adb port remains used and the app
		// won't start next time
		// Sometimes with kill-server it takes too long for the app to stop
		// becoming not responding
		int result = run("reverse --remove tcp:" + std::to_string(port));
		run("kill-server");

		if (result == 0)
		{
			LOG("[ADB:", port, "] Stopped");
			return true;
		}
		else
		{
			LOG("[ADB:", port, "] Failed to stop");
			return false;
		}
	}
}

#endif // _WIN32
#endif // ADB_HPP
