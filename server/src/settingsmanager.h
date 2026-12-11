#pragma once

#include <string>
#include <iostream>
#include <fstream>
#include <map>
#include <thread>
#include <mutex>
#include <atomic>
#include <condition_variable>

#include "input/inputmanager.hpp"
#include "logger.h"

#ifdef _WIN32
    #include "windows.h"
#endif

class SettingsManager
{
    public:
        SettingsManager();
        ~SettingsManager();

        void SetRunAtStartup(bool enabled);
        void SetMinimizeToTaskbar(bool enabled);
        bool GetRunAtStartup();
        bool GetMinToTaskbar();
        void SetMoveSensitivity(int value);
        void SetScrollSensitivity(int value);
        int GetMoveSensitivity();
        int GetScrollSensitivity();

        void ADBOn();
        void ADBOff();
        bool ADBOnOff();
        bool ADBState();

    private:
        std::ifstream fin;
        std::map<std::string, std::string> settings;

        bool bRunAtStartup;
        bool bMinToTaskbar;

        bool bAdbStarted;

        // Re-creates the adb reverse tunnel when the device's USB connection
        // resets (adb drops all tunnels when that happens)
        std::thread adbWatchdog;
        std::mutex adbWatchdogMutex;
        std::condition_variable adbWatchdogCv;
        std::atomic<bool> adbWatchdogRunning{false};

        void StartADBWatchdog();
        void StopADBWatchdog();

        std::string GetFilePath();
        void LoadConfigs();
        void SaveConfigs();
};