#include "Controller.h"

#include <chrono>

#include "ModemQuirks.h"
#include "NetConfig.h"
#include "Props.h"
#include "Report.h"

namespace pcmodem {

namespace {

constexpr const char* kPropEnabled = "persist.sys.pc.modem.enabled";
constexpr const char* kPropPrefix = "vendor.pc.modem.";
constexpr uint32_t kSession = 0;
constexpr int kRegisterWaitMs = 90000;
constexpr int kAttachWaitMs = 30000;
constexpr int kConnectWaitMs = 30000;
constexpr int kIpWaitMs = 8000;
constexpr int kIpPollMs = 500;
constexpr int kMonitorMs = 3000;
constexpr int kNoModemMs = 5000;

using Clock = std::chrono::steady_clock;

std::string describeLimited(const std::string& text) { return text.empty() ? "none" : text; }

std::string joinAddresses(const std::vector<std::string>& addresses) {
    std::string joined;
    for (const std::string& address : addresses) joined += (joined.empty() ? "" : ",") + address;
    return joined;
}

// What the SIM's state means for the person and for us: a state to show, and how long to wait before
// looking again (a SIM that is not there is checked rarely and silently).
struct SimOutcome {
    const char* state;
    const char* detail;
    int recheckMs;
};

SimOutcome describeSim(uint32_t readyState) {
    switch (readyState) {
        case mbim::kSimNotInitialized: return {"starting", "SIM not initialized yet", 2000};
        case mbim::kSimNotInserted: return {"no_sim", "no SIM card", 30000};
        case mbim::kSimBad: return {"sim_error", "SIM card rejected by the modem", 30000};
        case mbim::kSimFailure: return {"sim_error", "SIM card failure", 30000};
        case mbim::kSimNotActivated: return {"sim_error", "SIM card not activated", 30000};
        case mbim::kSimDeviceLocked: return {"sim_locked", "SIM card needs its PIN", 30000};
        default: return {"starting", "SIM state unknown", 5000};
    }
}

}  // namespace

DataSettings readDataSettings() {
    DataSettings settings;
    std::string enabled = readProp(kPropEnabled, "true");
    settings.isEnabled = enabled != "false" && enabled != "0";
    settings.accessPoint = readAccessPoint();
    return settings;
}

void Controller::stop() {
    isStopping_ = true;
    sleepChanged_.notify_all();
}

bool Controller::sleepFor(int ms) {
    std::unique_lock<std::mutex> lock(sleepLock_);
    sleepChanged_.wait_for(lock, std::chrono::milliseconds(ms), [this] { return isStopping_.load(); });
    return !isStopping_;
}

void Controller::publish(const std::string& state, const std::string& detail) {
    if (!isProbe_) writeProp(std::string(kPropPrefix) + "state", state);
    if (state == state_) return;
    state_ = state;
    report(Level::Info, "state: %s%s%s", state.c_str(), detail.empty() ? "" : " - ", detail.c_str());
}

void Controller::clearConnectionProps() {
    if (isProbe_) return;
    for (const char* name : {"iface", "ip4", "ip6", "gw4", "gw6", "dns4", "dns6", "mtu"}) {
        writeProp(std::string(kPropPrefix) + name, "");
    }
}

bool Controller::findModem(ModemInfo* modem) {
    std::vector<ModemInfo> modems = findModems();
    if (!isProbe_) writeProp(std::string(kPropPrefix) + "present", modems.empty() ? "0" : "1");
    if (modems.empty()) return false;
    *modem = modems.front();
    return true;
}

void Controller::run() {
    bool isReportedAbsent = false;
    while (isRunning()) {
        ModemInfo modem;
        if (!findModem(&modem)) {
            if (!isReportedAbsent) report(Level::Info, "no WWAN modem found; looking again every %d s", kNoModemMs / 1000);
            isReportedAbsent = true;
            publish("absent");
            sleepFor(kNoModemMs);
            continue;
        }
        isReportedAbsent = false;
        for (const std::string& line : describeModem(modem)) report(Level::Info, "%s", line.c_str());
        runModem(modem);
        sleepFor(kNoModemMs);
    }
}

void Controller::runModem(const ModemInfo& modem) {
    if (modem.controlKind != ControlKind::Mbim) {
        publish("gps_only", "the modem speaks QMI, not MBIM: mobile data is not supported, GPS may work");
        gps_.attach(modem, nullptr);
        while (isRunning() && !findModems().empty()) sleepFor(kNoModemMs);
        gps_.detach();
        return;
    }
    applyModemQuirks(modem);
    publish("starting", "opening MBIM");
    if (!link_.open(modem.control)) {
        publish("failed", "cannot open the MBIM channel");
        return;
    }
    gps_.attach(modem, &link_);
    readCaps();
    runDataLoop(modem);
    gps_.detach();
    disconnectData(modem);
    link_.close();
    clearConnectionProps();
}

void Controller::readCaps() {
    auto done = link_.command(mbim::kServiceBasicConnect, mbim::kCidDeviceCaps, false, {});
    auto caps = done && done->status == mbim::kStatusSuccess ? mbim::parseDeviceCaps(done->info) : std::nullopt;
    if (!caps) {
        report(Level::Warn, "device caps: no answer");
        return;
    }
    report(Level::Info, "device caps: type %u, cellular class 0x%x, data classes 0x%x, sim class %u, max sessions %u",
           caps->deviceType, caps->cellularClass, caps->dataClass, caps->simClass, caps->maxSessions);
    report(Level::Info, "device caps: id %s, firmware %s, hardware %s", describeLimited(caps->deviceId).c_str(),
           describeLimited(caps->firmwareInfo).c_str(), describeLimited(caps->hardwareInfo).c_str());
}

void Controller::runDataLoop(const ModemInfo& modem) {
    int failures = 0;
    while (isRunning() && link_.isAlive()) {
        DataSettings settings = readDataSettings();
        if (!settings.isEnabled) {
            disconnectData(modem);
            publish("disabled", "mobile data is off in Settings");
            if (!sleepFor(kMonitorMs)) return;
            continue;
        }
        isWaiting_ = false;
        if (!runSteps(modem, settings)) {
            if (isWaiting_) continue;  // it already waited
            failures = std::min(failures + 1, 6);
            int wait = std::min(5000 << failures, 60000);
            if (!sleepFor(wait)) return;
            continue;
        }
        failures = 0;
        // Connected: watch it until it drops or the person changes the settings.
        while (isRunning() && link_.isAlive() && isConnectionUp()) {
            DataSettings now = readDataSettings();
            if (now != settings) {
                report(Level::Info, "mobile data settings changed; reconnecting");
                break;
            }
            if (!sleepFor(kMonitorMs)) return;
        }
        if (isRunning() && link_.isAlive() && !isConnectionUp()) report(Level::Warn, "the data connection dropped; reconnecting");
        disconnectData(modem);
    }
}

bool Controller::runSteps(const ModemInfo& modem, const DataSettings& settings) {
    if (!isSimReady()) return false;
    if (!ensureRadioOn()) return false;
    if (!ensureRegistered()) return false;
    if (!ensureAttached()) return false;
    return connectData(modem, settings);
}

bool Controller::isSimReady() {
    auto done = link_.command(mbim::kServiceBasicConnect, mbim::kCidSubscriberReadyStatus, false, {});
    auto sim = done && done->status == mbim::kStatusSuccess ? mbim::parseSubscriberStatus(done->info) : std::nullopt;
    if (!sim) {
        publish("starting", "no answer about the SIM");
        return false;
    }
    if (sim->readyState == mbim::kSimInitialized) {
        imsi_ = sim->subscriberId;
        report(Level::Info, "sim: ready, iccid %s", describeLimited(sim->iccid).c_str());
        return true;
    }
    SimOutcome outcome = describeSim(sim->readyState);
    publish(outcome.state, outcome.detail);
    // No SIM or a locked one is not an error to retry loudly: look again later, silently.
    isWaiting_ = true;
    if (!isProbe_) sleepFor(outcome.recheckMs);
    return false;
}

bool Controller::ensureRadioOn() {
    auto done = link_.command(mbim::kServiceBasicConnect, mbim::kCidRadioState, false, {});
    auto radio = done && done->status == mbim::kStatusSuccess ? mbim::parseRadioState(done->info) : std::nullopt;
    if (!radio) {
        report(Level::Warn, "radio state: no answer");
        return false;
    }
    report(Level::Info, "radio: hardware %s, software %s", radio->hardware ? "on" : "off (rfkill)",
           radio->software ? "on" : "off");
    if (!radio->hardware) {
        publish("radio_off", "the radio is off with a hardware switch");
        isWaiting_ = true;
        if (!isProbe_) sleepFor(10000);
        return false;
    }
    if (radio->software) return true;
    auto set = link_.command(mbim::kServiceBasicConnect, mbim::kCidRadioState, true, mbim::buildRadioStateSet(true));
    report(Level::Info, "radio: turning on -> %s", set ? mbim::describeStatus(set->status).c_str() : "no answer");
    return set && set->status == mbim::kStatusSuccess;
}

bool Controller::ensureRegistered() {
    publish("searching", "looking for a network");
    auto set = link_.command(mbim::kServiceBasicConnect, mbim::kCidRegisterState, true, mbim::buildRegisterStateSetAutomatic());
    report(Level::Info, "register: automatic -> %s", set ? mbim::describeStatus(set->status).c_str() : "no answer");

    auto until = Clock::now() + std::chrono::milliseconds(kRegisterWaitMs);
    uint32_t lastState = ~0u;
    while (isRunning() && link_.isAlive() && Clock::now() < until) {
        auto done = link_.command(mbim::kServiceBasicConnect, mbim::kCidRegisterState, false, {});
        auto state = done && done->status == mbim::kStatusSuccess ? mbim::parseRegisterState(done->info) : std::nullopt;
        if (state && state->state != lastState) {
            lastState = state->state;
            report(Level::Info, "register: state %u, provider %s (%s), data classes 0x%x, nw error %u", state->state,
                   describeLimited(state->providerName).c_str(), describeLimited(state->providerId).c_str(),
                   state->availableDataClasses, state->networkError);
        }
        bool isRegistered = state && (state->state == mbim::kRegHome || state->state == mbim::kRegRoaming ||
                                      state->state == mbim::kRegPartner);
        if (isRegistered) {
            operatorName_ = state->providerName;
            isRoaming_ = state->state != mbim::kRegHome;
            if (!isProbe_) writeProp(std::string(kPropPrefix) + "operator", operatorName_);
            return true;
        }
        if (state && state->state == mbim::kRegDenied) {
            publish("denied", "the network refused the registration");
            return false;
        }
        if (!sleepFor(2000)) return false;
    }
    publish("searching", "no network found yet");
    return false;
}

bool Controller::ensureAttached() {
    auto set = link_.command(mbim::kServiceBasicConnect, mbim::kCidPacketService, true, mbim::buildPacketServiceSet(true));
    report(Level::Info, "packet service: attach -> %s", set ? mbim::describeStatus(set->status).c_str() : "no answer");
    auto until = Clock::now() + std::chrono::milliseconds(kAttachWaitMs);
    while (isRunning() && link_.isAlive() && Clock::now() < until) {
        auto done = link_.command(mbim::kServiceBasicConnect, mbim::kCidPacketService, false, {});
        auto service = done && done->status == mbim::kStatusSuccess ? mbim::parsePacketService(done->info) : std::nullopt;
        if (service && service->state == mbim::kPacketAttached) {
            report(Level::Info, "packet service: attached, data classes 0x%x, down %llu up %llu bit/s",
                   service->highestDataClass, static_cast<unsigned long long>(service->downlinkSpeed),
                   static_cast<unsigned long long>(service->uplinkSpeed));
            return true;
        }
        if (!sleepFor(1500)) return false;
    }
    publish("searching", "registered but not attached to packet data");
    return false;
}

std::vector<std::string> Controller::findAutomaticApns() {
    std::vector<std::string> apns = {""};  // the modem's own choice first
    auto done = link_.command(mbim::kServiceBasicConnect, mbim::kCidProvisionedContexts, false, {});
    if (done && done->status == mbim::kStatusSuccess) {
        for (const std::string& apn : mbim::parseProvisionedInternetApns(done->info)) apns.push_back(apn);
    }
    return apns;
}

std::vector<ConnectAttempt> Controller::findConnectAttempts(const DataSettings& settings) {
    AccessPoint point = selectAccessPoint(settings.accessPoint, imsi_);
    std::vector<std::string> apns = point.apn.empty() ? findAutomaticApns() : std::vector<std::string>{point.apn};
    return buildConnectAttempts(point, apns, isRoaming_);
}

bool Controller::connectData(const ModemInfo& modem, const DataSettings& settings) {
    publish("connecting", "starting the data session");
    bool isFirst = true;
    for (const ConnectAttempt& attempt : findConnectAttempts(settings)) {
        if (!isRunning() || !link_.isAlive()) return false;
        // A refused or empty session can leave the modem detached from packet data (#238: every later
        // attempt answered "packet service detached"); attach again before the next try.
        if (!isFirst && !ensureAttached()) continue;
        isFirst = false;
        if (!tryConnect(attempt)) continue;
        isConnected_ = true;  // from here on a disconnect deactivates the session
        connectedApn_ = attempt.apn;
        // An active session without addresses (#238's first try without credentials): the next attempt
        // (another IP type or authentication) may give them.
        if (!readIpConfiguration(modem)) {
            disconnectData(modem);
            continue;
        }
        if (!publishConnection(modem.networkInterface)) {
            disconnectData(modem);
            return false;
        }
        return true;
    }
    publish("failed", "the network refused the data connection; check the APN");
    return false;
}

bool Controller::tryConnect(const ConnectAttempt& attempt) {
    report(Level::Info, "connect: apn \"%s\" (%s), ip type %u, auth %u%s", attempt.apn.c_str(),
           attempt.apn.empty() ? "automatic" : "set", static_cast<unsigned>(attempt.ipType),
           static_cast<unsigned>(attempt.auth),
           attempt.user.empty() ? "" : ", user name set");
    auto set = link_.command(mbim::kServiceBasicConnect, mbim::kCidConnect, true,
                             mbim::buildConnectSet(kSession, true, attempt.apn, attempt.user, attempt.password,
                                                   attempt.auth, attempt.ipType));
    if (!set) {
        report(Level::Warn, "connect: no answer");
        return false;
    }
    auto info = mbim::parseConnectInfo(set->info);
    report(Level::Info, "connect: %s, activation %u, nw error %u", mbim::describeStatus(set->status).c_str(),
           info ? info->activation : 0, info ? info->networkError : 0);
    if (set->status != mbim::kStatusSuccess || !info) return false;
    if (info->activation == mbim::kActivated) return true;

    auto until = Clock::now() + std::chrono::milliseconds(kConnectWaitMs);
    while (isRunning() && Clock::now() < until && sleepFor(1000)) {
        if (isConnectionUp()) return true;
    }
    return false;
}

bool Controller::isConnectionUp() {
    auto done = link_.command(mbim::kServiceBasicConnect, mbim::kCidConnect, false, mbim::buildConnectQuery(kSession), 8000);
    auto info = done && done->status == mbim::kStatusSuccess ? mbim::parseConnectInfo(done->info) : std::nullopt;
    return info && info->activation == mbim::kActivated;
}

// A dual-stack session can report "activated" before the modem has its addresses (#238: IPv4v6 gave none, IPv4
// alone gave them), so ask again for a few seconds while the session stays up.
bool Controller::readIpConfiguration(const ModemInfo& modem) {
    std::optional<mbim::IpConfiguration> config;
    auto until = Clock::now() + std::chrono::milliseconds(kIpWaitMs);
    bool isFirst = true;
    while (isRunning() && link_.isAlive()) {
        auto done = link_.command(mbim::kServiceBasicConnect, mbim::kCidIpConfiguration, false,
                                  mbim::buildIpConfigurationQuery(kSession));
        if (isFirst || !done || done->status != mbim::kStatusSuccess) {
            report(Level::Info, "ip configuration: %s, %zu bytes", done ? mbim::describeStatus(done->status).c_str() : "no answer",
                   done ? done->info.size() : size_t{0});
        }
        isFirst = false;
        config = done && done->status == mbim::kStatusSuccess ? mbim::parseIpConfiguration(done->info) : std::nullopt;
        if (config && (!config->ipv4Addresses.empty() || !config->ipv6Addresses.empty())) break;
        if (Clock::now() >= until || !sleepFor(kIpPollMs) || !isConnectionUp()) break;
    }
    if (!config || (config->ipv4Addresses.empty() && config->ipv6Addresses.empty())) {
        report(Level::Warn, "ip configuration: the modem gave no address");
        return false;
    }
    ip_ = *config;
    for (const auto& address : ip_.ipv4Addresses) {
        report(Level::Info, "ip: %s/%u", mbim::describeIpv4(address.address).c_str(), address.prefix);
    }
    for (const auto& address : ip_.ipv6Addresses) {
        report(Level::Info, "ip: %s/%u", mbim::describeIpv6(address.address).c_str(), address.prefix);
    }
    if (ip_.ipv4Gateway) report(Level::Info, "ip: gateway %s", mbim::describeIpv4(*ip_.ipv4Gateway).c_str());
    if (ip_.ipv6Gateway) report(Level::Info, "ip: gateway %s", mbim::describeIpv6(*ip_.ipv6Gateway).c_str());
    for (const auto& dns : ip_.ipv4Dns) report(Level::Info, "ip: dns %s", mbim::describeIpv4(dns).c_str());
    for (const auto& dns : ip_.ipv6Dns) report(Level::Info, "ip: dns %s", mbim::describeIpv6(dns).c_str());
    report(Level::Info, "ip: mtu %u (v4) %u (v6), interface %s", ip_.ipv4Mtu, ip_.ipv6Mtu,
           describeLimited(modem.networkInterface).c_str());
    return true;
}

bool Controller::publishConnection(const std::string& interface) {
    if (isProbe_ || interface.empty()) {
        publish("connected", isProbe_ ? "probe: the configuration is not applied" : "no network interface to configure");
        return true;
    }
    LinkConfig config;
    for (const auto& address : ip_.ipv4Addresses) config.ipv4.push_back({address.address, address.prefix});
    for (const auto& address : ip_.ipv6Addresses) config.ipv6.push_back({address.address, address.prefix});
    uint32_t mtu = ip_.ipv4Mtu ? ip_.ipv4Mtu : ip_.ipv6Mtu;
    config.mtu = mtu >= 1280 && mtu <= 9000 ? mtu : 0;
    std::string error;
    if (!applyLinkConfig(interface, config, &error)) {
        report(Level::Error, "cannot configure %s: %s", interface.c_str(), error.c_str());
        publish("failed", "cannot configure the network interface");
        return false;
    }
    isConfigured_ = true;
    report(Level::Info, "%s is up with the modem's configuration", interface.c_str());

    std::vector<std::string> dns4, dns6;
    for (const auto& dns : ip_.ipv4Dns) dns4.push_back(mbim::describeIpv4(dns));
    for (const auto& dns : ip_.ipv6Dns) dns6.push_back(mbim::describeIpv6(dns));
    auto prefixed = [](const std::string& text, uint32_t prefix) { return text + "/" + std::to_string(prefix); };
    std::string prefix = kPropPrefix;
    writeProp(prefix + "iface", interface);
    writeProp(prefix + "ip4", ip_.ipv4Addresses.empty() ? "" : prefixed(mbim::describeIpv4(ip_.ipv4Addresses[0].address), ip_.ipv4Addresses[0].prefix));
    writeProp(prefix + "ip6", ip_.ipv6Addresses.empty() ? "" : prefixed(mbim::describeIpv6(ip_.ipv6Addresses[0].address), ip_.ipv6Addresses[0].prefix));
    writeProp(prefix + "gw4", ip_.ipv4Gateway ? mbim::describeIpv4(*ip_.ipv4Gateway) : "");
    writeProp(prefix + "gw6", ip_.ipv6Gateway ? mbim::describeIpv6(*ip_.ipv6Gateway) : "");
    writeProp(prefix + "dns4", joinAddresses(dns4));
    writeProp(prefix + "dns6", joinAddresses(dns6));
    writeProp(prefix + "mtu", std::to_string(config.mtu));
    // Last: the app builds the network when the state says connected.
    publish("connected", "apn " + (connectedApn_.empty() ? std::string("automatic") : connectedApn_));
    return true;
}

void Controller::disconnectData(const ModemInfo& modem) {
    if (isConnected_ && link_.isAlive()) {
        auto done = link_.command(mbim::kServiceBasicConnect, mbim::kCidConnect, true,
                                  mbim::buildConnectSet(kSession, false, "", "", "", mbim::kAuthNone, mbim::kIpDefault), 8000);
        report(Level::Info, "disconnect -> %s", done ? mbim::describeStatus(done->status).c_str() : "no answer");
    }
    isConnected_ = false;
    clearConnectionProps();
    if (!isConfigured_ || modem.networkInterface.empty()) return;
    isConfigured_ = false;
    std::string error;
    if (!clearLinkConfig(modem.networkInterface, &error)) {
        report(Level::Warn, "cannot clear %s: %s", modem.networkInterface.c_str(), error.c_str());
    }
}

void Controller::probe() {
    ModemInfo modem;
    if (!findModem(&modem)) {
        report(Level::Warn, "probe: no WWAN modem found (looked for cdc_mbim and qmi_wwan USB interfaces and the wwan class)");
        return;
    }
    for (const std::string& line : describeModem(modem)) report(Level::Info, "%s", line.c_str());
    applyModemQuirks(modem);
    if (modem.controlKind != ControlKind::Mbim) {
        report(Level::Warn, "probe: the modem speaks QMI, not MBIM: no data test, GPS only");
        gps_.attach(modem, nullptr);
    } else if (!link_.open(modem.control)) {
        report(Level::Error, "probe: cannot open the MBIM channel");
        gps_.attach(modem, nullptr);
    } else {
        gps_.attach(modem, &link_);
        readCaps();
        DataSettings settings = readDataSettings();
        report(Level::Info, "probe: mobile data %s, access point: %s", settings.isEnabled ? "on" : "off",
               describeAccessPoint(settings.accessPoint).c_str());
        bool isUp = runSteps(modem, settings);
        report(Level::Info, "probe: data %s", isUp ? "connected (the configuration above is what the modem gave)" : "did not connect");
        disconnectData(modem);
    }
    gps_.runProbe(90000);
    gps_.detach();
    link_.close();
}

}  // namespace pcmodem
