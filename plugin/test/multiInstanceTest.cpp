// Multi-instance checks of SynthLib's VST3 wrapper, linked straight against it with a fake plug-in
// that records which instance every call reaches. Host classes after GenBridge's tools/vst3check.cpp.
#include <CoreFoundation/CoreFoundation.h>
#include <pthread.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstunits.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/gui/iplugview.h"

#include "synthlibPlugin.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

static int gFailures = 0;

static void check(const char * what, bool ok) {
    printf("  %-60s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) {
        gFailures++;
    }
}

// ---- the fake plug-in --------------------------------------------------------------------------

struct Fake {
    int     tag;
    double  values[2];
    int     sets;
    int     messages;
    int64_t lastMessage;
};

static Fake * gCreated[8];
static int    gCreatedCount = 0;

static void * fake_create(const tSynthLibPluginDesc *) {
    Fake * f = new Fake();
    f->tag = gCreatedCount + 1;
    gCreated[gCreatedCount++] = f;
    return f;
}
static int gStrange = 0;    // ids the plug-in does not have
static void fake_destroy(void * inst) { delete (Fake *)inst; }
static void fake_set(void * inst, uint32_t id, double v) {
    Fake * f = (Fake *)inst;
    if (id < 2) { f->values[id] = v; f->sets++; } else { gStrange++; }
}
static double fake_get(void * inst, uint32_t id) { return (id < 2) ? ((Fake *)inst)->values[id] : 0.0; }
static uint32_t fake_latency(void * inst) { return (uint32_t)(((Fake *)inst)->tag * 100); }
static float gLevel = 1.0f;   // what the fake renders: a constant
static int      gProcessCalls = 0, gResets = 0;
static void fake_reset(void *) { gResets++; }
static uint32_t gHeardCount = 0;       // what it was fed: how many channels, and which were there
static uint32_t gHeard      = 0;
static void fake_process(void *, const float * const * in, uint32_t numIn, float ** out, uint32_t numOut, uint32_t frames,
                         const tSynthLibTransport *) {
    gProcessCalls++;
    gHeardCount = (in != nullptr) ? numIn : 0;
    gHeard      = 0;
    for (uint32_t c = 0; c < gHeardCount; c++) { gHeard |= (in[c] != nullptr) ? (1u << c) : 0u; }
    for (uint32_t c = 0; c < numOut; c++) {
        for (uint32_t i = 0; i < frames; i++) { out[c][i] = gLevel; }
    }
}
static void fake_message(void * inst, const char *, int64_t value) {
    Fake * f = (Fake *)inst;
    f->messages++;
    f->lastMessage = value;
}

static tSynthLibParam gParams[2] = {
    { 0, "One", "One", eSynthLibUnitPercent, 0.0, 100.0, 0.0, 0, SYNTHLIB_MIDI_MOD_WHEEL, 0 },
    { 1, "Two", "Two", eSynthLibUnitPercent, 0.0, 100.0, 0.0, 0, SYNTHLIB_MIDI_NONE, 0 },
};
static const tSynthLibBus gOut[1] = { { "Out", 2, false, true } };
static const uint8_t gProc[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
static const uint8_t gCtrl[16] = { 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1 };

static const tSynthLibBus gIn[3] = { { "In", 2, false, true }, { "Side", 1, true, false }, { "Return", 2, true, false } };

static tSynthLibPluginDesc make_desc(void) {
    tSynthLibPluginDesc d;
    memset(&d, 0, sizeof(d));
    d.name = "Fake"; d.vendor = "Test"; d.version = "0";
    d.isInstrument = true;
    d.outputs = gOut; d.numOutputs = 1;
    d.inputs = gIn; d.numInputs = 3;
    d.wantsMidiIn = true;
    d.controllerAppliesParams = true;
    d.wantsBypass = true;
    d.vst3ProcessorUid = gProc; d.vst3ControllerUid = gCtrl;
    d.params = gParams; d.numParams = 2;
    d.cb.create = fake_create; d.cb.destroy = fake_destroy;
    d.cb.setParam = fake_set; d.cb.getParam = fake_get;
    d.cb.latencySamples = fake_latency; d.cb.message = fake_message;
    d.cb.process = fake_process; d.cb.reset = fake_reset;
    return d;
}
static const tSynthLibPluginDesc gDesc = make_desc();
static const tSynthLibPluginSet  gSet  = { &gDesc, 1 };

static const tSynthLibPluginSet * test_variants(void) { return &gSet; }
extern "C" bool synthlib_vst3_request_resize(void *, double, double) { return false; }

IPlugView * synthlib_vst3_create_view(const tSynthLibPluginDesc *, void *, FUnknown *, double, double *) {
    return nullptr;
}

SYNTHLIB_PLUGIN_REGISTER(test_variants, "synthlib-test")

extern "C" IPluginFactory * PLUGIN_API GetPluginFactory(void);

// ---- a minimal host ----------------------------------------------------------------------------

class BytesStream : public IBStream {
public:
    explicit BytesStream(const std::vector<uint8_t> & b) : bytes(b) {}
    std::vector<uint8_t> bytes;
    size_t               at = 0;
    tresult PLUGIN_API queryInterface(const TUID, void ** o) override { *o = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef(void) override { return 1; }
    uint32 PLUGIN_API release(void) override { return 1; }
    tresult PLUGIN_API read(void * to, int32 want, int32 * got) override {
        size_t n = (bytes.size() - at < (size_t)want) ? (bytes.size() - at) : (size_t)want;
        memcpy(to, bytes.data() + at, n);
        at += n;
        if (got != nullptr) { *got = (int32)n; }
        return kResultOk;
    }
    tresult PLUGIN_API write(void *, int32, int32 *) override { return kResultFalse; }
    tresult PLUGIN_API seek(int64 pos, int32, int64 *) override { at = (size_t)pos; return kResultOk; }
    tresult PLUGIN_API tell(int64 * pos) override { *pos = (int64)at; return kResultOk; }
};

// a saved project's bytes with the bypass in them and nothing else
static std::vector<uint8_t> bypass_state(double value) {
    std::vector<uint8_t> b(24, 0);
    uint32_t             one = 1, id = SYNTHLIB_BYPASS_PARAM_ID;
    memcpy(&b[0], "SLP2", 4);
    memcpy(&b[4], &one, 4);
    memcpy(&b[8], &id, 4);
    memcpy(&b[12], &value, 8);
    return b;
}

class Attributes : public IAttributeList {
public:
    std::map<std::string, int64> ints;
    tresult PLUGIN_API queryInterface(const TUID, void ** o) override { *o = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef(void) override { return 1; }
    uint32 PLUGIN_API release(void) override { return 1; }
    tresult PLUGIN_API setInt(AttrID id, int64 value) override { ints[id] = value; return kResultOk; }
    tresult PLUGIN_API getInt(AttrID id, int64 & value) override {
        auto it = ints.find(id);
        if (it == ints.end()) { return kResultFalse; }
        value = it->second;
        return kResultOk;
    }
    tresult PLUGIN_API setFloat(AttrID, double) override { return kResultFalse; }
    tresult PLUGIN_API getFloat(AttrID, double &) override { return kResultFalse; }
    tresult PLUGIN_API setString(AttrID, const TChar *) override { return kResultFalse; }
    tresult PLUGIN_API getString(AttrID, TChar *, uint32) override { return kResultFalse; }
    tresult PLUGIN_API setBinary(AttrID, const void *, uint32) override { return kResultFalse; }
    tresult PLUGIN_API getBinary(AttrID, const void *&, uint32 &) override { return kResultFalse; }
};

class Message final : public IMessage {
public:
    std::string id;
    Attributes  attrs;
    int32       rc = 1;
    tresult PLUGIN_API queryInterface(const TUID, void ** o) override { *o = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef(void) override { return (uint32)++rc; }
    uint32 PLUGIN_API release(void) override {
        int32 c = --rc;
        if (c == 0) { delete this; return 0; }
        return (uint32)c;
    }
    FIDString PLUGIN_API getMessageID(void) override { return id.c_str(); }
    void PLUGIN_API setMessageID(FIDString newId) override { id = (newId != nullptr) ? newId : ""; }
    IAttributeList * PLUGIN_API getAttributes(void) override { return &attrs; }
};

class HostApp : public IHostApplication {
public:
    tresult PLUGIN_API queryInterface(const TUID iid, void ** o) override {
        QUERY_INTERFACE(iid, o, FUnknown::iid, IHostApplication)
        QUERY_INTERFACE(iid, o, IHostApplication::iid, IHostApplication)
        *o = nullptr;
        return kNoInterface;
    }
    uint32 PLUGIN_API addRef(void) override { return 1; }
    uint32 PLUGIN_API release(void) override { return 1; }
    tresult PLUGIN_API getName(String128 name) override { name[0] = 0; return kResultOk; }
    tresult PLUGIN_API createInstance(TUID cid, TUID, void ** obj) override {
        if (memcmp(cid, IMessage::iid.toTUID(), sizeof(TUID)) == 0) {
            *obj = (IMessage *)new Message();
            return kResultOk;
        }
        *obj = nullptr;
        return kResultFalse;
    }
};

class Handler : public IComponentHandler {
public:
    int        edits = 0;
    ParamID    lastId = 9999;
    ParamValue lastValue = -1.0;
    int        restarts = 0;
    int32      restartFlags = 0;
    IEditController * readBack = nullptr;   // a host that asks the controller for the value it was just given
    ParamValue readValue = -1.0;
    tresult PLUGIN_API queryInterface(const TUID, void ** o) override { *o = nullptr; return kNoInterface; }
    uint32 PLUGIN_API addRef(void) override { return 1; }
    uint32 PLUGIN_API release(void) override { return 1; }
    tresult PLUGIN_API beginEdit(ParamID) override { return kResultOk; }
    tresult PLUGIN_API performEdit(ParamID id, ParamValue v) override {
        edits++; lastId = id; lastValue = v;
        if (readBack != nullptr) { readValue = readBack->getParamNormalized(id); }
        return kResultOk;
    }
    tresult PLUGIN_API endEdit(ParamID) override { return kResultOk; }
    tresult PLUGIN_API restartComponent(int32 flags) override { restarts++; restartFlags |= flags; return kResultOk; }
};

struct Pair {
    IComponent *      proc = nullptr;
    IEditController * ctrl = nullptr;
    Handler           handler;
};

static HostApp gHost;

static void make_pair(IPluginFactory * factory, Pair & p, bool connect) {
    TUID pc, cc;
    memcpy(pc, gProc, 16);
    memcpy(cc, gCtrl, 16);
    factory->createInstance(pc, IComponent::iid, (void **)&p.proc);
    factory->createInstance(cc, IEditController::iid, (void **)&p.ctrl);
    p.proc->initialize(&gHost);
    p.ctrl->initialize(&gHost);
    p.ctrl->setComponentHandler(&p.handler);

    if (connect) {
        IConnectionPoint * a = nullptr;
        IConnectionPoint * b = nullptr;
        p.proc->queryInterface(IConnectionPoint::iid, (void **)&a);
        p.ctrl->queryInterface(IConnectionPoint::iid, (void **)&b);
        a->connect(b);
        b->connect(a);
        a->release();
        b->release();
    }
}

static void free_pair(Pair & p) {
    p.ctrl->terminate();
    p.proc->terminate();
    p.ctrl->release();
    p.proc->release();
}

static uint32 latency_of(Pair & p) {
    IAudioProcessor * ap = nullptr;
    p.proc->queryInterface(IAudioProcessor::iid, (void **)&ap);
    uint32 l = ap->getLatencySamples();
    ap->release();
    return l;
}

static void * edit_from_thread(void * inst) {
    synthlib_plugin_param_edited(inst, 0, 0.9);
    return nullptr;
}

#define BURST    (3000)

// a program change on the audio thread: a whole sound's edits in one go, more than once round the queue
static void * burst_from_thread(void * inst) {
    for (int i = 0; i < BURST; i++) {
        synthlib_plugin_param_edited(inst, 1, (double)i / BURST);
    }
    return nullptr;
}

int main(void) {
    IPluginFactory * factory = GetPluginFactory();
    Pair             p1, p2, p3;

    printf("two connected pairs\n");
    make_pair(factory, p1, true);
    make_pair(factory, p2, true);
    Fake * f1 = gCreated[0];
    Fake * f2 = gCreated[1];

    p1.ctrl->setParamNormalized(0, 0.3);
    check("controller 1 edit reaches instance 1", fabs(f1->values[0] - 0.3) < 1e-9);
    check("controller 1 edit does not reach instance 2", f2->sets == 0);
    p2.ctrl->setParamNormalized(0, 0.7);
    check("controller 2 edit reaches instance 2", fabs(f2->values[0] - 0.7) < 1e-9);
    check("instance 1 unchanged by controller 2", fabs(f1->values[0] - 0.3) < 1e-9);

    p1.handler.readBack = p1.ctrl;
    synthlib_plugin_param_edited(f1, 1, 0.4);
    check("a host reading the value back during the edit gets the new one", fabs(p1.handler.readValue - 0.4) < 1e-9);
    check("param_edited(inst 1) reaches handler 1", (p1.handler.edits == 1) && (p1.handler.lastId == 1)
          && (fabs(p1.handler.lastValue - 0.4) < 1e-9));
    check("param_edited(inst 1) does not reach handler 2", p2.handler.edits == 0);
    check("controller 1 now reports 0.4", fabs(p1.ctrl->getParamNormalized(1) - 0.4) < 1e-9);
    check("param_value(inst 1) is 0.4", fabs(synthlib_plugin_param_value(f1, 1) - 0.4) < 1e-9);
    check("param_value(inst 2) is unaffected", fabs(synthlib_plugin_param_value(f2, 1)) < 1e-9);

    synthlib_plugin_latency_changed(f2);
    check("latency_changed(inst 2) restarts handler 2 only",
          (p2.handler.restarts == 1) && (p2.handler.restartFlags == kLatencyChanged)
          && (p1.handler.restarts == 0));
    check("processor 1 latency 100", latency_of(p1) == 100);
    check("processor 2 latency 200", latency_of(p2) == 200);

    check("send_message(inst 1) returns true", synthlib_plugin_send_message(f1, "hello", 5));
    check("message arrives at instance 1 with its value", (f1->messages == 1) && (f1->lastMessage == 5));
    check("message did not arrive at instance 2", f2->messages == 0);

    pthread_t thread;
    pthread_create(&thread, nullptr, edit_from_thread, f2);
    pthread_join(thread, nullptr);
    int before = p2.handler.edits;
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.2, false);
    check("an edit from a worker thread is posted, not run in place", before == 0);
    check("... and arrives at handler 2 on the main thread",
          (p2.handler.edits == 1) && (p2.handler.lastId == 0) && (fabs(p2.handler.lastValue - 0.9) < 1e-9));

    for (int round = 0; round < 4; round++) {
        int edits = p2.handler.edits;

        pthread_create(&thread, nullptr, burst_from_thread, f2);
        pthread_join(thread, nullptr);
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.2, false);
        check("a burst of edits from a worker thread all arrive", p2.handler.edits == (edits + BURST));
        check("... the last of them last", (p2.handler.lastId == 1) && (fabs(p2.handler.lastValue - ((double)(BURST - 1) / BURST)) < 1e-9));
    }

    printf("a third, UNCONNECTED pair while two others live\n");
    make_pair(factory, p3, false);
    Fake * f3 = gCreated[2];
    int    s1 = f1->sets, s2 = f2->sets;
    p3.ctrl->setParamNormalized(0, 0.5);
    check("an unbound controller with 3 instances reaches none", (f1->sets == s1) && (f2->sets == s2) && (f3->sets == 0));
    synthlib_plugin_param_edited(f3, 0, 0.5);
    check("param_edited(inst 3) has no controller to reach", p3.handler.edits == 0);

    printf("the two connected pairs go away\n");
    free_pair(p1);
    free_pair(p2);
    p3.ctrl->setParamNormalized(0, 0.6);
    check("the unbound controller now falls back to the sole instance", fabs(f3->values[0] - 0.6) < 1e-9);
    synthlib_plugin_param_edited(f3, 1, 0.25);
    check("... and param_edited(inst 3) reaches it", (p3.handler.edits == 1) && (p3.handler.lastId == 1));

    printf("calls that stop and start again\n");   // synthlibPluginVst3.cpp notes §14
    IAudioProcessor * audio = nullptr;
    p3.proc->queryInterface(IAudioProcessor::iid, (void **)&audio);
    ProcessSetup setup = { kRealtime, kSample32, 512, 48000.0 };
    audio->setupProcessing(setup);
    p3.proc->setActive(true);
    audio->setProcessing(true);
    static float     left[512], right[512];
    float *          channels[2] = { left, right };
    AudioBusBuffers  bus = {};
    bus.numChannels      = 2;
    bus.channelBuffers32 = channels;
    ProcessData data = {};
    data.processMode = kRealtime; data.symbolicSampleSize = kSample32; data.numSamples = 512;
    data.numOutputs = 1; data.outputs = &bus;
    audio->process(data);
    check("the first block of all is untouched", (left[0] == 1.0f) && (left[511] == 1.0f));
    audio->setProcessing(false);
    audio->setProcessing(true);
    audio->process(data);
    check("the first block after setProcessing fades in from 0", (left[0] == 0.0f) && (left[479] < 1.0f) && (left[480] == 1.0f));
    audio->process(data);
    check("the next is untouched", (left[0] == 1.0f) && (right[511] == 1.0f));
    usleep(120000);
    audio->process(data);
    check("after 120 ms of no calls it fades in again", (left[0] == 0.0f) && (fabsf(left[240] - 0.5f) < 0.01f) && (left[480] == 1.0f));
    check("... with silenceFlags clear", bus.silenceFlags == 0);
    gLevel = 0.0f;
    audio->process(data);
    check("an all-zero block sets both silenceFlags", bus.silenceFlags == 3);
    printf("more than one input bus\n");
    float           side[2][64] = {}, * mainIn[2] = { side[0], side[1] }, * oneIn[1] = { side[0] };
    AudioBusBuffers ins[3]      = {};
    IComponent *    comp        = p3.proc;

    ins[0].numChannels = 2; ins[0].channelBuffers32 = mainIn;
    ins[1].numChannels = 1; ins[1].channelBuffers32 = oneIn;
    ins[2].numChannels = 2; ins[2].channelBuffers32 = mainIn;
    check("three are declared", comp->getBusCount(kAudio, kInput) == 3);
    audio->process(data);
    check("no buses at all: nothing", gHeardCount == 0);
    data.numInputs = 3; data.inputs = ins;
    audio->process(data);
    check("buses not activated are NULL channels", (gHeardCount == 5) && (gHeard == 0x3));
    comp->activateBus(kAudio, kInput, 2, true);
    audio->process(data);
    check("one activated is heard in its own place", (gHeardCount == 5) && (gHeard == 0x1b));
    ins[0].channelBuffers32 = nullptr;
    audio->process(data);
    check("without the main one", (gHeardCount == 5) && (gHeard == 0x18));
    ins[0].channelBuffers32 = mainIn;
    comp->activateBus(kAudio, kInput, 2, false);
    comp->activateBus(kAudio, kInput, 1, true);
    data.numInputs = 2;
    audio->process(data);
    check("a host that offers two of them", (gHeardCount == 5) && (gHeard == 0x7));

    printf("bypassed by the host\n");   // synthlibPluginVst3.cpp notes §16
    gLevel = 1.0f;
    check("the wrapper's own parameter comes last", p3.ctrl->getParameterCount() == 3);
    ParameterInfo info = {};
    p3.ctrl->getParameterInfo(2, info);
    check("... and says what it is", (info.id == SYNTHLIB_BYPASS_PARAM_ID) && ((info.flags & ParameterInfo::kIsBypass) != 0) && (info.stepCount == 1));
    audio->process(data);
    BytesStream on(bypass_state(1.0)), out(bypass_state(0.0));
    int         resets = gResets;
    int         strange = gStrange, calls = gProcessCalls;
    gCreated[gCreatedCount - 1]->values[1] = 0.7;
    p3.proc->setState(&on);
    check("the plug-in is not told", gStrange == strange);
    check("a parameter the state does not name is at its default", gCreated[gCreatedCount - 1]->values[1] == 0.0);
    audio->process(data);
    check("it fades out", (left[0] > 0.99f) && (fabsf(left[240] - 0.5f) < 0.01f) && (left[511] == 0.0f) && (gResets == resets + 1));
    calls = gProcessCalls;
    audio->process(data);
    check("then is not run, and says it is silent", (gProcessCalls == calls) && (left[0] == 0.0f) && (bus.silenceFlags == 3));
    p3.proc->setState(&out);
    audio->process(data);
    audio->process(data);
    check("and fades back in", (gProcessCalls == calls + 1) && (left[0] < 0.01f) && (left[511] == 1.0f));

    audio->setProcessing(false);
    p3.proc->setActive(false);
    audio->release();
    free_pair(p3);

    printf("a list of programs, only with a program parameter\n");
    IEditController *     ctrl = nullptr;
    IUnitInfo *           unit = nullptr;
    UnitInfo              root = {};
    ProgramListInfo       list = {};
    UnitID                which = -1;
    String128             name = {};
    TUID                  cc;
    tSynthLibParam        was  = gParams[1];
    memcpy(cc, gCtrl, 16);
    factory->createInstance(cc, IEditController::iid, (void **)&ctrl);
    check("none without one", ctrl->queryInterface(IUnitInfo::iid, (void **)&unit) != kResultOk);
    gParams[1].flags     = SYNTHLIB_PARAM_PROGRAM;
    gParams[1].stepCount = 127;
    check("one with it", (ctrl->queryInterface(IUnitInfo::iid, (void **)&unit) == kResultOk) && (unit->getUnitCount() == 1));
    check("a channel's unit has the list of 128", (unit->getUnitByBus(kEvent, kInput, 0, 3, which) == kResultOk)
          && (unit->getUnitInfo(0, root) == kResultOk) && (root.id == which)
          && (unit->getProgramListInfo(0, list) == kResultOk) && (list.id == root.programListId) && (list.programCount == 128));
    check("each program has a name", (unit->getProgramName(list.id, 127, name) == kResultOk) && (name[0] != 0)
          && (unit->getProgramName(list.id, 128, name) != kResultOk));
    unit->release();
    ctrl->release();
    gParams[1] = was;

    printf("%s (%d failure%s)\n", (gFailures == 0) ? "ALL PASSED" : "FAILED", gFailures, (gFailures == 1) ? "" : "s");
    return (gFailures == 0) ? 0 : 1;
}
