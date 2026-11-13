"""Host regression checks of the sketch's actual motor-control functions.

Run: python3 test_motor_control.py
Mocks the hardware/library boundary; does NOT verify electrical pulse timing.
"""
from pathlib import Path
import subprocess
import tempfile

source = Path(__file__).with_name('Stanchion_3Wheel_RMT_Controller.ino').read_text()

def between(start, end):
    return source[source.index(start):source.index(end, source.index(start))]

stub = r'''
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cassert>
#include <iostream>
using std::isfinite;
constexpr int D0=1,D1=2,D2=3,D3=4,D4=5,D8=7,D9=8;
constexpr float PI=3.14159265358979323846f;
constexpr int HIGH=1,LOW=0,MOVE_OK=0;
using portMUX_TYPE=int;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) ((void)0)
#define portEXIT_CRITICAL(x) ((void)0)
uint32_t clockMs=0;
int enableLevel=HIGH;
uint32_t millis(){return clockMs;}
void digitalWrite(int,int v){enableLevel=v;}
void delayMicroseconds(uint32_t){}
struct SerialMock {void println(const char*){}} Serial;
struct FastAccelStepperEngine {};
struct FastAccelStepper {
 bool active=false; int speed=0, direction=1, starts=0, stops=0, aborts=0;
 bool reject=false;
 int getCurrentSpeedInMilliHz(){return active?speed*direction*1000:0;}
 bool isRunning(){return active;}
 int setSpeedInHz(uint32_t hz){speed=hz;return reject?-1:0;}
 int runForward(){active=true;direction=1;++starts;return MOVE_OK;}
 int runBackward(){active=true;direction=-1;++starts;return MOVE_OK;}
 void stopMove(){++stops;} // Complete the simulated ramp explicitly in tests.
 void forceStopAndNewPosition(int){active=false;++aborts;}
};
'''
parts = [
    between('struct Motor {', '// 通信安全状态机'),
    between('constexpr uint8_t MOTOR_COUNT', 'void remoteWatchdogTask'),
    between('bool driversEnabled', 'void printHelp()'),
]
tests = r'''
int main(){
 FastAccelStepper motors[3];
 for(int i=0;i<3;++i)m[i].stepper=&motors[i];
 motorReady=true;
 // Right translation must leave wheel 1 stopped, preserving latest pin mapping.
 assert(STEP_PINS[1]==D8 && STEP_PINS[2]==D3);
 setBodyVelocity(20,0,0);serviceMotors();
 assert(motors[0].starts==0 && motors[1].direction==-1 && motors[2].direction==1);
 assert(std::abs(m[1].targetRate+m[2].targetRate)<.01f);
 int starts=motors[1].starts;
 for(int i=0;i<100;++i){setBodyVelocity(20,0,0);serviceMotors();}
 assert(motors[1].starts==starts); // Heartbeats do not restart ramps.
 // Reversal waits for all queued motion of that axis to finish.
 setBodyVelocity(-20,0,0);serviceMotors();
 assert(motors[1].stops==1 && motors[1].direction==-1);
 serviceMotors();assert(motors[1].stops==1);
 motors[1].active=motors[2].active=false;serviceMotors();
 assert(motors[1].direction==1 && motors[2].direction==-1);
 setBodyVelocity(0,0,0);serviceMotors();
 motors[1].active=motors[2].active=false;serviceMotors();
 assert(m[1].appliedHz==0 && !m[1].braking);
 disableMotors();assert(enableLevel==HIGH && !driversEnabled);
 for(auto &v:m)assert(v.targetRate==0 && v.appliedHz==0);
 // Resume after hard stop and preserve proportional speed cap.
 setBodyVelocity(10000,20000,3);serviceMotors();
 for(auto &v:m)assert(std::abs(v.targetRate)<=MAX_STEPS_S+.01f);
 assert(driversEnabled && enableLevel==LOW);
 // Independent watchdog cuts EN even without calling the network loop.
 clockMs=100;assert(refreshRemoteDeadline());
 clockMs=499;checkRemoteDeadline();assert(enableLevel==LOW);
 clockMs=500;checkRemoteDeadline();assert(enableLevel==HIGH && remoteHasExpired());
 assert(!refreshRemoteDeadline()); // Late packets cannot silently rearm.
 driversEnabled=false;enableMotors();assert(!driversEnabled && enableLevel==HIGH);
 disableMotors();assert(!remoteHasExpired());
 clockMs=0xffffff00u;assert(refreshRemoteDeadline());
 clockMs+=400;checkRemoteDeadline();assert(remoteHasExpired());
 // A failed driver command disables every axis and latches an initialization fault.
 disableMotors();motors[1].reject=true;
 setBodyVelocity(20,0,0);serviceMotors();
 assert(!motorReady && enableLevel==HIGH && !driversEnabled);
 std::cout<<"PASS: zero wheel, heartbeat, reversal, smooth/hard stop, restart, speed cap, watchdog/rollover, fault shutdown\n";
}
'''
with tempfile.TemporaryDirectory() as temp:
    path = Path(temp)
    (path/'test.cpp').write_text(stub + '\n'.join(parts) + tests)
    subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-const-variable', str(path/'test.cpp'), '-o', str(path/'test')], check=True)
    subprocess.run([str(path/'test')], check=True)
