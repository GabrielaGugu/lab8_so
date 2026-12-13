#include <iostream>
#include <fstream>
#include <vector>
#include <chrono>
#include <string>
#include <cstdlib>
#include <ctime>
#include <windows.h>

using namespace std;

const int W = 4;

struct CarReq {
    int id;
    int dir;
    int weight;
    int delay_ms;
    int cross_ms;
    HANDLE sem;
};

HANDLE mtx;
int active_dir = -1;
int active_count = 0;
int active_weight = 0;
vector<CarReq*> wait_q[2];

ofstream log_file;
auto start_time = chrono::steady_clock::now();
long long last_ts = 0;

long long get_timestamp_us() {
    auto now = chrono::steady_clock::now();
    long long ts = chrono::duration_cast<chrono::microseconds>(now - start_time).count();
    if (ts <= last_ts) ts = last_ts + 1;
    return last_ts = ts;
}

void log_event(int id, int dir, int weight, const string& ev, int bridge_w) {
    log_file << get_timestamp_us() << " "
             << id << " "
             << (dir == 0 ? "N" : "S") << " "
             << weight << " NORM "
             << ev << " "
             << bridge_w << "\n" << flush;
}

bool can_enter(int dir, int idx) {
    CarReq* c = wait_q[dir][idx];
    if (active_count > 0 && active_dir != dir) return false;
    return (active_weight + c->weight <= W);
}

void admit_car(int dir, int idx) {
    CarReq* c = wait_q[dir][idx];
    active_dir = dir;
    active_count++;
    active_weight += c->weight;
    wait_q[dir].erase(wait_q[dir].begin() + idx);
    log_event(c->id, c->dir, c->weight, "ENTER", active_weight);
}

CarReq* find_next_to_wake() {
    if (active_count > 0) {
        for (int i = 0; i < (int)wait_q[active_dir].size(); ++i)
            if (can_enter(active_dir, i)) return wait_q[active_dir][i];
        return nullptr;
    }
    for (int d = 0; d < 2; ++d)
        for (int i = 0; i < (int)wait_q[d].size(); ++i)
            if (can_enter(d, i)) return wait_q[d][i];
    return nullptr;
}

void enter_bridge(CarReq* c) {
    WaitForSingleObject(mtx, INFINITE);
    log_event(c->id, c->dir, c->weight, "REQ", active_weight);

    int my_idx = (int)wait_q[c->dir].size();
    wait_q[c->dir].push_back(c);

    if (can_enter(c->dir, my_idx)) {
        admit_car(c->dir, my_idx);
        ReleaseSemaphore(mtx, 1, nullptr);
        return;
    }

    ReleaseSemaphore(mtx, 1, nullptr);
    WaitForSingleObject(c->sem, INFINITE);

    int cur_idx = 0;
    while (wait_q[c->dir][cur_idx] != c) cur_idx++;
    admit_car(c->dir, cur_idx);

    CarReq* nxt = find_next_to_wake();
    ReleaseSemaphore(nxt ? nxt->sem : mtx, 1, nullptr);
}

void exit_bridge(CarReq* c) {
    WaitForSingleObject(mtx, INFINITE);
    active_count--;
    active_weight -= c->weight;
    if (active_count == 0) active_dir = -1;

    log_event(c->id, c->dir, c->weight, "EXIT", active_weight);

    CarReq* nxt = find_next_to_wake();
    ReleaseSemaphore(nxt ? nxt->sem : mtx, 1, nullptr);
}

DWORD WINAPI car_thread(LPVOID arg) {
    CarReq* c = (CarReq*)arg;
    Sleep(c->delay_ms);
    enter_bridge(c);
    Sleep(c->cross_ms);
    exit_bridge(c);
    return 0;
}

int main(int argc, char* argv[]) {
    srand((unsigned)time(nullptr));
    string mode = (argc > 1) ? argv[1] : "random";
    string out_name = "log_windows_v1.txt";
    vector<CarReq> cars;

    if (mode == "opus") {
        out_name = "log_windows_v1_opus.txt";
        cars.push_back({1, 0, 2, 0, 60, nullptr});
        cars.push_back({2, 1, 2, 10, 40, nullptr});
        for (int i = 3; i <= 14; ++i)
            cars.push_back({i, 0, 1, 15 + (i - 3) * 15, 60, nullptr});
    } else if (mode == "grea") {
        out_name = "log_windows_v1_grea.txt";
        cars.push_back({1, 0, 2, 0, 70, nullptr});
        cars.push_back({2, 0, 3, 10, 40, nullptr});
        for (int i = 3; i <= 14; ++i)
            cars.push_back({i, 0, 1, 15 + (i - 3) * 15, 70, nullptr});
    } else {
        for (int i = 1; i <= 60; ++i)
            cars.push_back({i, rand() % 2, 1 + rand() % 3, rand() % 201, 15 + rand() % 31, nullptr});
    }

    log_file.open(out_name);
    mtx = CreateSemaphore(nullptr, 1, 1, nullptr);
    vector<HANDLE> handles(cars.size());

    for (size_t i = 0; i < cars.size(); ++i) {
        cars[i].sem = CreateSemaphore(nullptr, 0, 1, nullptr);
        handles[i] = CreateThread(nullptr, 0, car_thread, &cars[i], 0, nullptr);
    }

    WaitForMultipleObjects((DWORD)handles.size(), handles.data(), TRUE, INFINITE);

    for (size_t i = 0; i < cars.size(); ++i) {
        CloseHandle(handles[i]);
        CloseHandle(cars[i].sem);
    }
    CloseHandle(mtx);
    log_file.close();

    cout << "Executat " << out_name << "\n";
    return 0;
}