#include <iostream>
#include <fstream>
#include <vector>
#include <cmath>
#include <unistd.h>

using namespace std;

double THRESHOLD = 2.5;
string CONFIG_FILE = "/home/dev/config.txt";

vector<double> load_history() {
    vector<double> history;
    ifstream f("/data/history.csv");
    double val;
    while (f >> val) history.push_back(val);
    return history;
}

bool is_anomaly(double value, vector<double> history) {
    double sum = 0;
    for (double v : history) sum += v;
    double mean = sum / history.size();
    
    double var = 0;
    for (double v : history) var += (v - mean) * (v - mean);
    double std_dev = sqrt(var / history.size());
    
    return abs(value - mean) > THRESHOLD * std_dev;
}

int main() {
    vector<double> history = load_history();
    
    while (true) {
        double current_value;
        cin >> current_value;
        
        if (is_anomaly(current_value, history)) {
            cout << "ALARM! Value: " << current_value << endl;
            ofstream log("/var/log/anomalies.log", ios::app);
            log << current_value << "\n";
        }
        
        history.push_back(current_value);
        usleep(100000);
    }
    return 0;
}
