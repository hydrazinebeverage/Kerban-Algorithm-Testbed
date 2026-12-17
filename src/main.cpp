#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <chrono>
#include <cmath>
#include <iomanip>
#include <thread>
#include <sstream>
#include <stdexcept>
#include <iostream>
#include <string_view>
#include <krpc.hpp>
#include <krpc/services/krpc.hpp>
#include <krpc/services/space_center.hpp>
#include <optional>
#include <windows.h>
#include "source.hpp"
#include "win_text.hpp"

namespace {
constexpr char client_name[] = "KSPController";

std::wstring from_utf8(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                         text.size(), nullptr, 0);
    if (!size) throw std::runtime_error("Invalid UTF-8 in output");
    std::wstring wide(size, L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                            text.size(), wide.data(), size) != size)
        throw std::runtime_error("UTF-8 conversion failed");
    return wide;
}

// Bypass the console code page. Files and pipes still receive UTF-8.
void print_utf8(const std::string& text, bool error = false) {
    HANDLE out = GetStdHandle(error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode;
    if (!GetConsoleMode(out, &mode)) {
        (error ? std::cerr : std::cout) << text << std::flush;
        return;
    }
    const auto wide = from_utf8(text);
    for (size_t pos = 0; pos < wide.size();) {
        DWORD written = 0;
        if (!WriteConsoleW(out, wide.data() + pos, wide.size() - pos, &written, nullptr)
            || !written) throw std::runtime_error("Console output failed");
        pos += written;
    }
}

int offline_check() {
    krpc::schema::ConnectionRequest request;
    constexpr char sample[] = "坎巴拉X";
    request.set_client_name(sample);
    krpc::schema::ConnectionRequest decoded;
    if (!decoded.ParseFromString(request.SerializeAsString()) ||
        from_utf8(decoded.client_name()) != L"\u574e\u5df4\u62c9X") {
        std::cerr << "kRPC message round trip failed\n";
        return 1;
    }
    print_utf8("Offline OK: " + decoded.client_name() + "\n");
    return 0;
}

using SpaceCenter = krpc::services::SpaceCenter;

void telemetry(SpaceCenter& center, SpaceCenter::Vessel& vessel) {
    using namespace std::chrono_literals;
    using Clock = std::chrono::steady_clock;
    auto flight = vessel.flight(vessel.orbit().body().reference_frame());
    auto ut = center.ut_stream();
    auto altitude = flight.mean_altitude_stream();
    auto vertical = flight.vertical_speed_stream();
    for (auto* stream : {&ut, &altitude, &vertical}) stream->set_rate(10.0f);

    const auto start = Clock::now();
    double first_ut = 0;
    double previous_ut = 0;
    for (int i = 0; i < 10; ++i) {
        std::this_thread::sleep_until(start + (i + 1) * 1s);
        // Require fresh updates even when the vessel is stationary.
        if (!ut.wait(2.0) || !altitude.wait(2.0) || !vertical.wait(2.0))
            throw std::runtime_error("Telemetry timeout. Check KSP and the TCP server.");
        const double now = ut(), height = altitude(), speed = vertical();
        if (!std::isfinite(now) || !std::isfinite(height) || !std::isfinite(speed))
            throw std::runtime_error("Non-finite telemetry value");
        if (i == 0) first_ut = now;
        else if (now <= previous_ut)
            throw std::runtime_error("Game time did not advance. Check pause state.");
        previous_ut = now;
        std::ostringstream row;
        row << std::fixed << std::setprecision(3) << "[" << i + 1 << "/10] "
            << "UT+" << now - first_ut << " s | Alt: " << height
            << " m | Vertical: " << speed << " m/s\n";
        print_utf8(row.str());
    }
    print_utf8("Telemetry OK: 10/10\n");
}

int read_server(std::string_view mode) {
    using namespace std::chrono_literals;
    auto connection = krpc::connect(client_name, "127.0.0.1", 50000, 3s, 10s);
    krpc::services::KRPC service(connection);
    print_utf8("Server version: " + service.get_status().version + "\n");
    if (mode != "--status") {
        krpc::services::SpaceCenter center(connection);
        auto vessel = center.active_vessel();
        if (!vessel) {
            std::cerr << "No active vessel. Enter the flight scene and try again.\n";
            return 3;
        }
        auto name = vessel->name();
        auto body = vessel->orbit().body().name();
        auto altitude = vessel->flight(std::nullopt).mean_altitude();
        std::ostringstream report;
        report << "Vessel: " << name << "\nBody: " << body
               << "\nMean altitude: " << altitude << " m\n";
        print_utf8(report.str());
        if (mode == "--telemetry") telemetry(center, *vessel);
    }
    return 0;
}
}

int main(int argc, char** argv) {
    try {
        if (argc == 1) return offline_check();
        if (argc == 2) {
            const std::string_view mode = argv[1];
            if (mode == "--snapshot" || mode == "--demo") {
                auto src = mode == "--demo" ? lab::simulation() : lab::connectGame();
                lab::Timeline clock;
                for (int i = 0; i < 3000; ++i) {
                    auto sample = src->poll();
                    if (sample && clock.stamp(*sample) && sample->dt > 0) {
                        print_utf8(src->vessel + " | UT " + std::to_string(sample->ut)
                            + " | dt " + std::to_string(sample->dt)
                            + " | altitude " + std::to_string(sample->altitude) + "\n");
                        return 0;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
                throw std::runtime_error("No advancing UT");
            }
            if (mode == "--status" || mode == "--vessel" || mode == "--telemetry")
                return read_server(mode);
        }
        std::cerr << "Usage: ksp_controller [--status | --vessel | --telemetry | --snapshot | --demo]\n";
        return 2;
    } catch (const std::exception& error) {
        try {
            print_utf8(std::string("kRPC error: ") + lab::messageUtf8(error.what()) + "\n", true);
        } catch (...) {
            std::cerr << "kRPC error: " << error.what() << '\n';
        }
        return 1;
    }
}
