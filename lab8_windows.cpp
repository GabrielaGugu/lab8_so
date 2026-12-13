#include <iostream>
#include <fstream>
#include <vector>
#include <chrono>
#include <string>
#include <cstdlib>
#include <ctime>
#include <windows.h>

using namespace std;

const int W = 4;         // Greutate maxima pe pod (tone)
const int K = 3;         // Maxim K masini din sens opus inaintea unei masini care asteapta
const int P = 1;         // Maxim P masini din acelasi sens venite ulterior care pot depasi
const int NUM_CARS = 60; // Minim 50 conform cerintei (<= 64 limita WaitForMultipleObjects)

struct CarReq {
    int id;
    int dir;                // 0 = N, 1 = S
    int weight;             // 1..3 tone
    int opp_entered;        // Cate masini din sens opus au intrat de cand asteapta
    int same_entered_after; // Cate masini din acelasi sens (venite dupa ea) au depasit-o
    HANDLE sem;             // Semafor Win32 privat (initializat cu 0)
};

HANDLE mtx;                 // Semafor Win32 binar (initializat cu 1)
int active_dir = -1;        // -1 = pod liber, 0 = N, 1 = S
int active_count = 0;       // Numar masini pe pod
int active_weight = 0;      // Greutate totala curenta pe pod
int last_dir = 1;           // Ultimul sens activ
vector<CarReq*> wait_q[2];  // Cozi de asteptare pe sensuri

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

    if (active_count > 0 && active_dir != dir) return false; // Regula a)
    if (active_weight + c->weight > W) return false;         // Regula b)

    // Regula f)
    int opp = 1 - dir;
    bool my_head_starved = (!wait_q[dir].empty() && wait_q[dir][0]->opp_entered >= K);
    bool opp_head_starved = (!wait_q[opp].empty() && wait_q[opp][0]->opp_entered >= K);
    if (opp_head_starved && !my_head_starved) return false;
    if (opp_head_starved && my_head_starved && active_count == 0 && dir == last_dir) return false;

    // Regula g)
    for (int j = 0; j < idx; ++j) {
        if (wait_q[dir][j]->same_entered_after >= P) return false;
    }

    return true;
}

void admit_car(int dir, int idx) {
    CarReq* c = wait_q[dir][idx];
    active_dir = dir;
    active_count++;
    active_weight += c->weight;
    last_dir = dir;

    for (CarReq* w : wait_q[1 - dir]) w->opp_entered++;
    for (int j = 0; j < idx; ++j) wait_q[dir][j]->same_entered_after++;

    wait_q[dir].erase(wait_q[dir].begin() + idx);
    log_event(c->id, c->dir, c->weight, "ENTER", active_weight);
}

CarReq* find_next_to_wake() {
    if (active_count > 0) {
        for (int i = 0; i < (int)wait_q[active_dir].size(); ++i)
            if (can_enter(active_dir, i)) return wait_q[active_dir][i];
        return nullptr;
    }

    int order[2] = {1 - last_dir, last_dir};
    for (int d : order)
        for (int i = 0; i < (int)wait_q[d].size(); ++i)
            if (can_enter(d, i)) return wait_q[d][i];
    return nullptr;
}

void enter_bridge(CarReq* c) {
    WaitForSingleObject(mtx, INFINITE);
    log_event(c->id, c->dir, c->weight, "REQ", active_weight);

    int my_idx = (int)wait_q[c->dir].size();
    wait_q[c->dir].push_back(c);

    // Regula e)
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
    Sleep(rand() % 201);
    enter_bridge(c);
    Sleep(15 + rand() % 31);
    exit_bridge(c);
    return 0;
}

int main() {
    srand((unsigned)time(nullptr));

    log_file.open("log_windows.txt");
    if (!log_file) {
        cerr << "Nu s-a putut deschide log_windows.txt\n";
        return 1;
    }

    mtx = CreateSemaphore(nullptr, 1, 1, nullptr);
    CarReq cars[NUM_CARS];
    HANDLE handles[NUM_CARS];

    for (int i = 0; i < NUM_CARS; ++i) {
        cars[i] = {i + 1, rand() % 2, 1 + rand() % 3, 0, 0, CreateSemaphore(nullptr, 0, 1, nullptr)};
        handles[i] = CreateThread(nullptr, 0, car_thread, &cars[i], 0, nullptr);
    }

    WaitForMultipleObjects(NUM_CARS, handles, TRUE, INFINITE);

    for (int i = 0; i < NUM_CARS; ++i) {
        CloseHandle(handles[i]);
        CloseHandle(cars[i].sem);
    }
    CloseHandle(mtx);
    log_file.close();

    cout << "Executie finalizata.\n";
    return 0;
}