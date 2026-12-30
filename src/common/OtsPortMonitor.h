//
// OMNeT Optical Network Simulator
//
// OtsPortMonitor — OSC receiver of an OTS port (end of a span).
//
// Every span end (ROADM degree ingress, inline EDFA input) terminates the OSC
// launched by the element at the other end of the span. The monitor follows
// the OSC LaserStatus and reports the alarm transitions:
//
//   UNKNOWN --OSC on--> UP                  (port armed, no alarm)
//   UP      --OSC off-> DOWN                raise lossOfSignal + lossOfSignalOSC (OTS)
//   DOWN    --OSC on--> UP                  clear lossOfSignal + lossOfSignalOSC
//
// A port that never received an OSC stays UNKNOWN and never alarms. The OSC
// and the payload share the fiber, so in this model losing the OSC means
// losing all the light of the span: both alarms are raised together.
//

#ifndef __OTS_PORT_MONITOR_H
#define __OTS_PORT_MONITOR_H

#include <vector>

#include "messages/OpticalSignal_m.h"
#include "southbound/AlarmTypes.h"

class OtsPortMonitor
{
  public:
    enum class OscState { UNKNOWN, UP, DOWN };

    struct Transition {
        ProbableCause cause;
        bool raise;
    };

    /**
     * @brief Update the OSC state with a received OSC LaserStatus
     * @return Alarm transitions caused by the update (empty if none)
     */
    std::vector<Transition> onOscStatus(const LaserStatus *osc)
    {
        std::vector<Transition> transitions;
        if (osc->isOn()) {
            if (state_ == OscState::DOWN) {
                transitions.push_back({ProbableCause::LossOfSignal, false});
                transitions.push_back({ProbableCause::LossOfSignalOSC, false});
            }
            state_ = OscState::UP;
        }
        else if (state_ == OscState::UP) {
            state_ = OscState::DOWN;
            transitions.push_back({ProbableCause::LossOfSignal, true});
            transitions.push_back({ProbableCause::LossOfSignalOSC, true});
        }
        return transitions;
    }

    OscState getState() const { return state_; }

  private:
    OscState state_ = OscState::UNKNOWN;
};

/**
 * @brief Emit the OTS alarm transitions of a port as opticalAlarm events
 */
inline void emitOtsTransitions(cComponent *component, simsignal_t signal,
                               const std::vector<OtsPortMonitor::Transition> &transitions,
                               const std::string &circuitPack, const std::string &port)
{
    for (const auto &t : transitions) {
        OpticalAlarmEvent event;
        event.cause = t.cause;
        event.resourceType = ResourceType::Interface;
        event.circuitPack = circuitPack;
        event.port = port;
        event.raise = t.raise;
        component->emit(signal, &event);
    }
}

#endif // __OTS_PORT_MONITOR_H
