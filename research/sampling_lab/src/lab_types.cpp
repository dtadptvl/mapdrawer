#include "lab_types.hpp"

#include <cmath>
#include <cstdlib>

namespace lab {

const char* experimentShortName(ExperimentId id) {
    switch (id) {
        case ExperimentId::A_ConstantVelocity: return "EXP_A_CONST_VEL";
        case ExperimentId::B_TimeVsDistance: return "EXP_B_TIME_VS_DIST";
        case ExperimentId::C_ZigzagSweep: return "EXP_C_ZIGZAG";
        case ExperimentId::D_EndpointReg: return "EXP_D_ENDPOINT";
        case ExperimentId::E_StrokeTransitions: return "EXP_E_TRANSITIONS";
        case ExperimentId::F_SustainedDrawing: return "EXP_F_SUSTAINED";
        case ExperimentId::G_EnvironmentBenchmark: return "EXP_G_ENV_BENCH";
        case ExperimentId::QuickStartMatrix: return "QUICK_START_MATRIX";
        case ExperimentId::FullEmpiricalMatrix: return "FULL_EMPIRICAL_MATRIX";
        case ExperimentId::AutoResearchSuite: return "AUTO_RESEARCH_SUITE";
        case ExperimentId::SamplingIdentification: return "SAMPLING_IDENTIFICATION";
        case ExperimentId::SamplingEvidenceCheck: return "SAMPLING_EVIDENCE_CHECK";
    }
    return "UNKNOWN";
}

const char* orientationName(Orientation o) {
    switch (o) {
        case Orientation::Horizontal: return "horizontal";
        case Orientation::Vertical: return "vertical";
        case Orientation::DiagDownRight: return "diag_down_right";
        case Orientation::DiagUpRight: return "diag_up_right";
    }
    return "horizontal";
}

const char* endpointModeName(EndpointMode m) {
    switch (m) {
        case EndpointMode::ImmediateRelease: return "immediate_release";
        case EndpointMode::StationaryDwell: return "stationary_dwell";
        case EndpointMode::LandingZone: return "landing_zone";
        case EndpointMode::Retrace: return "retrace";
        case EndpointMode::RetraceMatchedDuration: return "retrace_matched_duration";
        case EndpointMode::RepeatedIdenticalCoords: return "repeated_identical_coords";
        case EndpointMode::LandingZoneMatchedDuration: return "landing_zone_matched_duration";
        case EndpointMode::RepeatedMovement: return "repeated_movement";
    }
    return "stationary_dwell";
}

const char* sweepParamName(SweepParameter p) {
    switch (p) {
        case SweepParameter::None: return "none";
        case SweepParameter::VelocityPxPerSec: return "velocity_px_s";
        case SweepParameter::EventIntervalMs: return "event_interval_ms";
        case SweepParameter::EventDisplacementPx: return "event_displacement_px";
        case SweepParameter::ZigzagVertexIntervalMs: return "zigzag_vertex_interval_ms";
        case SweepParameter::EndpointDwellMs: return "endpoint_dwell_ms";
        case SweepParameter::LandingZonePx: return "landing_zone_px";
        case SweepParameter::RetraceDistPx: return "retrace_dist_px";
        case SweepParameter::CtrlDownSettleMs: return "ctrl_down_settle_ms";
        case SweepParameter::LmbDownSettleMs: return "lmb_down_settle_ms";
        case SweepParameter::InitialMoveDelayMs: return "initial_move_delay_ms";
        case SweepParameter::FinalMoveToLmbUpMs: return "final_move_to_lmb_up_ms";
        case SweepParameter::LmbUpToCtrlUpMs: return "lmb_up_to_ctrl_up_ms";
        case SweepParameter::PenUpMoveDelayMs: return "pen_up_move_delay_ms";
        case SweepParameter::InterStrokeGapMs: return "inter_stroke_gap_ms";
        case SweepParameter::SustainedStrokeCount: return "sustained_stroke_count";
    }
    return "none";
}

const char* eventTypeName(LabEventType t) {
    switch (t) {
        case LabEventType::CtrlDown: return "CTRL_DOWN";
        case LabEventType::CtrlUp: return "CTRL_UP";
        case LabEventType::LmbDown: return "LMB_DOWN";
        case LabEventType::LmbUp: return "LMB_UP";
        case LabEventType::MovePenUp: return "MOVE_PEN_UP";
        case LabEventType::MoveDraw: return "MOVE_DRAW";
        case LabEventType::MoveRepeatCoord: return "MOVE_REPEAT_COORD";
        case LabEventType::MoveRetrace: return "MOVE_RETRACE";
        case LabEventType::MoveLanding: return "MOVE_LANDING";
        case LabEventType::DwellNoop: return "DWELL_NOOP";
        case LabEventType::RestoreCursor: return "RESTORE_CURSOR";
        case LabEventType::EmergencyCtrlUp: return "EMERGENCY_CTRL_UP";
        case LabEventType::EmergencyLmbUp: return "EMERGENCY_LMB_UP";
    }
    return "UNKNOWN";
}

const char* lobbyTypeName(LobbyType l) {
    return (l == LobbyType::HostedPrivateLobby) ? "hosted_private_lobby" : "local_host";
}

const char* windowModeName(WindowMode w) {
    switch (w) {
        case WindowMode::Borderless: return "borderless";
        case WindowMode::Fullscreen: return "fullscreen";
        case WindowMode::Windowed: return "windowed";
    }
    return "borderless";
}

const char* inputTransportName(InputTransport t) {
    switch (t) {
        case InputTransport::Local: return "local";
        case InputTransport::Parsec: return "parsec";
        case InputTransport::DeskIn: return "deskin";
    }
    return "local";
}

const char* observerPerspectiveName(ObserverPerspective p) {
    switch (p) {
        case ObserverPerspective::Drawer: return "drawer";
        case ObserverPerspective::TeammateObserver: return "teammate_observer";
        case ObserverPerspective::ReplaySourceTV: return "replay_sourcetv";
    }
    return "drawer";
}

std::vector<double> defaultSweepValues(ExperimentId expId, SweepParameter param) {
    switch (param) {
        case SweepParameter::None:
            return {};
        case SweepParameter::VelocityPxPerSec:
            return {100.0, 150.0, 200.0, 300.0, 450.0, 600.0, 830.0, 1000.0, 1200.0};
        case SweepParameter::EventIntervalMs:
            if (expId == ExperimentId::B_TimeVsDistance) {
                return {4.0, 8.0, 12.0, 16.67, 25.0, 33.33, 50.0};
            }
            return {2.0, 4.0, 6.0, 8.0, 10.0, 12.0, 15.0, 16.67, 20.0, 25.0, 30.0, 33.33, 40.0, 50.0, 60.0};
        case SweepParameter::EventDisplacementPx:
            return {1.0, 2.0, 3.0, 4.5, 6.0, 8.0, 12.0};
        case SweepParameter::ZigzagVertexIntervalMs:
            if (expId == ExperimentId::SamplingEvidenceCheck)
                return {30, 33.33, 38, 40, 45, 50, 55, 60};
            if (expId == ExperimentId::SamplingIdentification)
                return {25.0, 30.0, 32.0, 33.33, 35.0, 36.0, 37.0, 38.0, 39.0, 40.0, 41.0, 42.0, 45.0, 50.0, 60.0};
            return {5.0, 8.0, 12.0, 16.67, 20.0, 25.0, 33.33, 45.0, 60.0, 70.0};
        case SweepParameter::EndpointDwellMs:
            return {0.0, 10.0, 20.0, 30.0, 40.0, 60.0, 100.0};
        case SweepParameter::LandingZonePx:
            return {4.0, 8.0, 12.0, 16.0, 20.0};
        case SweepParameter::RetraceDistPx:
            return {2.0, 4.0, 6.0, 8.0};
        case SweepParameter::CtrlDownSettleMs:
        case SweepParameter::LmbDownSettleMs:
        case SweepParameter::InitialMoveDelayMs:
        case SweepParameter::FinalMoveToLmbUpMs:
            return {0.0, 8.0, 16.0, 25.0, 35.0, 50.0};
        case SweepParameter::LmbUpToCtrlUpMs:
        case SweepParameter::PenUpMoveDelayMs:
            return {0.0, 6.0, 12.0, 20.0, 35.0, 50.0};
        case SweepParameter::InterStrokeGapMs:
            return {0.0, 20.0, 50.0, 100.0, 200.0};
        case SweepParameter::SustainedStrokeCount:
            return {6.0, 12.0, 24.0, 36.0};
    }
    return {};
}

std::vector<double> parseSweepValueList(const std::wstring& text) {
    std::vector<double> vals;
    std::wstring cur;
    auto flushToken = [&]() {
        if (cur.empty()) return;
        wchar_t* endPtr = nullptr;
        double v = std::wcstod(cur.c_str(), &endPtr);
        if (endPtr != cur.c_str() && *endPtr == L'\0' && std::isfinite(v) && std::abs(v) <= 10000.0) {
            vals.push_back(v);
        }
        cur.clear();
    };
    for (wchar_t ch : text) {
        if (ch == L',' || ch == L';' || ch == L' ' || ch == L'\t') {
            flushToken();
        } else {
            cur.push_back(ch);
        }
    }
    flushToken();
    return vals;
}

} // namespace lab
