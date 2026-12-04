/*
 * EStride is largely based on the open-source implementation of the
 * 1st-place Championship Value Prediction (CVP-1) submission.
 *
 * The version in this codebase is adapted and modified for our environment
 * by Yibo Zhang <yb_zhang@mail.ustc.edu.cn>; it is not intended to be a
 * bit-exact copy of the original code.
 *
 * For detailed background and reference material:
 * Paper: https://microarch.org/cvp1/papers/Seznec.pdf
 * Open-source implementation:
 *     https://www.microarch.org/cvp1/code/Seznec.tar.gz
 * Official website: https://www.microarch.org/cvp1/
 */

#include "cpu/valuepred/enhanced_stride.hh"

#include <algorithm>
#include <cassert>
#include <cstdlib>

#include "base/bitfield.hh"
#include "base/logging.hh"
#include "base/trace.hh"
#include "debug/EStride.hh"

namespace gem5
{

namespace valuepred
{

//*********************** InflightWindow *************************
EStride::InflightWindow::InflightWindow(const std::string &name,
                                        int window_tag_length,
                                        bool ideal_window)
    : Named(name),
      windowTagLength(window_tag_length),
      idealWindow(ideal_window),
      windowActiveCount(0),
      lastSeqNum(0)
{
    // simple hash plan
    if (idealWindow) {
        hashMethod = [](Addr x, int target_length) -> uint64_t { return x; };
    } else {
        hashMethod = [](Addr x, int target_length) -> uint64_t {
            x ^= (x >> 33);
            x *= 0xff51afd7ed558ccd;
            x ^= (x >> 33);
            x *= 0xc4ceb9fe1a85ec53;
            x ^= (x >> 33);
            return x & mask(target_length);
        };
    }
}

int
EStride::InflightWindow::addToInflightWindow(Addr pc)
{
    uint64_t key = hashMethod(pc, windowTagLength);

    ++windowActiveCount;
    DPRINTF(EStride, "inflight window add[count: %d]  => pc: %lX \n",
            windowActiveCount, pc);

    return windows[key]++;
}

void
EStride::InflightWindow::removeFromWindow(Addr pc, InstSeqNum seq_num)
{
    // Instructions renamed before the last squash were dropped from the
    // window by that squash.
    if (seq_num <= lastSeqNum) {
        return;
    }

    uint64_t key = hashMethod(pc, windowTagLength);
    auto it = windows.find(key);
    panic_if(it == windows.end() || it->second <= 0,
             "Inflight window underflow for pc %#x [sn:%llu]", pc, seq_num);

    --windowActiveCount;
    assert(windowActiveCount >= 0);
    DPRINTF(EStride, "inflight window remove[count: %d]  => pc: %lX \n",
            windowActiveCount, pc);

    if (--it->second == 0) {
        windows.erase(it);
    }
}

void
EStride::InflightWindow::squash(InstSeqNum seq_num)
{
    DPRINTF(EStride, "squash make inflight count window be zero\n");
    windows.clear();
    windowActiveCount = 0;
    lastSeqNum = seq_num;
}

void
EStride::InflightWindow::reset()
{
    windows.clear();
    windowActiveCount = 0;
    lastSeqNum = 0;
}

//****************************************************************

EStride::EStrideStats::EStrideStats(statistics::Group *parent)
    : statistics::Group(parent),
      ADD_STAT(allocate, statistics::units::Count::get(),
               "Record the assignment of valuepred_unit entries"),
      ADD_STAT(strideNotEquals, statistics::units::Count::get(),
               "Record the situations of stride not equals"),
      ADD_STAT(strideEquals, statistics::units::Count::get(),
               "Record the situations of stride equals"),
      ADD_STAT(inflightSH, statistics::units::Count::get(),
               "Records the number of inflight instructions")
{}

EStride::EStride(const Params &params)
    : VPUnit(params),
      ways(params.ways),
      strideWidth(params.strideWidth),
      tagWidth(params.tagWidth),
      logESTBEntrys(params.logESTBEntrys),
      entryCounts(1 << logESTBEntrys),
      logMaxConfidence(params.logMaxConfidence),
      maxConfidence(1 << logMaxConfidence),
      confidenceThreshold(
          static_cast<int>(params.thresholdPercent * maxConfidence)),
      enableTimeMsgInUpdate(params.enableTimeMsgInUpdate),
      esstats(this)
{
    fatal_if(ways <= 0, "EStride ways must be > 0");
    fatal_if(strideWidth <= 0 || strideWidth >= 64,
             "EStride strideWidth must be in (0, 64)");
    fatal_if(tagWidth <= 0 || tagWidth > 32,
             "EStride tagWidth must be in (0, 32]");
    fatal_if(logESTBEntrys <= 0 || logESTBEntrys >= 32,
             "EStride logESTBEntrys must be in (0, 32)");
    fatal_if(logMaxConfidence <= 0 || logMaxConfidence >= 31,
             "EStride logMaxConfidence must be in (0, 31)");
    fatal_if(params.inflightWindowTagLength <= 0,
             "EStride inflightWindowTagLength must be > 0");

    inflightWindows.reserve(numThreads);
    for (ThreadID tid = 0; tid < numThreads; ++tid) {
        inflightWindows.emplace_back(
            name() + ".inflightWindow" + std::to_string(tid),
            params.inflightWindowTagLength, params.idealWindow);
    }

    esTables.resize(ways);
    for (auto &table : esTables) {
        table.resize(entryCounts);
    }

    // init stats
    esstats.allocate.init(ways, entryCounts);
    esstats.strideNotEquals.init(ways, entryCounts);
    esstats.strideEquals.init(ways, entryCounts);
    // The global inflight window size should be slightly larger than the
    // ROB.
    esstats.inflightSH.init(400);

    DPRINTF(EStride, "ways: %d | strideWidth: %d bits | tagWidth: %d bits\n",
            ways, strideWidth, tagWidth);
    DPRINTF(EStride, "EStride table entries: %d\n", entryCounts);
    DPRINTF(EStride, "maxConfidence: %d | confidenceThreshold: %d\n",
            maxConfidence, confidenceThreshold);
    DPRINTF(EStride, "inflightWindowTagLength: %d\n",
            params.inflightWindowTagLength);
    DPRINTF(EStride, "enableTimeMsgInUpdate (needs pmu support): %s\n",
            enableTimeMsgInUpdate ? "yes" : "no");
}

//*********************** auxiliary methods **************************

int64_t
EStride::extendStride(int64_t entry_stride) const
{
    uint64_t truncated =
        static_cast<uint64_t>(entry_stride) & mask(strideWidth);
    return static_cast<int64_t>(sext(truncated, strideWidth));
}

uint32_t
EStride::pcHashToWayIndex(Addr pc, int way) const
{
    uint64_t hash = pc;
    for (int k = 1; k <= ways; k++) {
        int shift = ((k * logESTBEntrys) - way) % 64;
        if (shift < 0) {
            shift += 64;
        }
        hash ^= (pc >> shift);
    }

    return hash & mask(logESTBEntrys);
}

uint32_t
EStride::pcHashToTag(Addr pc, int way) const
{
    int j = ways - way;
    if (j < 0) {
        j = 0;
    }

    uint64_t hash = pc;
    for (int k = 1; k <= ways + 1; k++) {
        int shift = ((k * logESTBEntrys) - j) % 64;
        if (shift < 0) {
            shift += 64;
        }
        hash ^= (pc >> shift);
    }

    return hash & mask(tagWidth);
}

uint32_t
EStride::compareTags(uint32_t tag1, uint32_t tag2) const
{
    return (tag1 & mask(tagWidth)) ^ (tag2 & mask(tagWidth));
}

EStride::UpdateConfDecision
EStride::decideToUpdate(const ESUpdateMetaData *es_update_metadata,
                        int64_t stride)
{
    // todo: different update strategy
    // todo: The current update strategy is close to 100% probability and
    // will have to be changed subsequently.
    auto try_update_once = [&]() -> bool {
        // uint64_t inflightTime = es_update_metadata->inflightTime;
        // int quick = inflightTime <= FASTINSTTIME;
        // int notl1miss = inflightTime <= L1HITMAXTIME;
        // int notl2miss = inflightTime <= L2HITMAXTIME;
        // int notl3miss = inflightTime <= L3HITMAXTIME;
        // int isLoad = es_update_metadata->isLoadInst;

        // int denominator = (1 << (notl1miss + notl2miss + notl3miss +
        //                          2 * quick + 2 * !isLoad)) - 1;

        // return (!es_update_metadata->actualValue || stride) &&
        //        ((rng->random<int>() & denominator) == 0);

        // try once func should support more func to DSE
        return true;
    };

    bool should_update = try_update_once();
    // Longer strides will get more update possibilities.
    if (std::abs(stride) >= 8) {
        should_update |= try_update_once();
    }
    if (std::abs(stride) >= 64) {
        should_update |= try_update_once();
    }

    bool final_update =
        should_update &&
        ((std::abs(stride) > 1) || !es_update_metadata->isLoadInst ||
         ((stride == -1) && ((rng->random<int32_t>() & 1) == 0)) ||
         ((stride == 1) && ((rng->random<int32_t>() & 3) == 0)));

    return {final_update, 1};
}

uint32_t
EStride::tryDecUseful(const ESEntry &entry)
{
    uint32_t k = 2 + 2 * (entry.confidence > maxConfidence / 8) +
                 2 * (entry.confidence >= maxConfidence / 4);
    return rng->random<uint32_t>() & mask(k);
}

//****************************************************************

VPResult
EStride::doPredict(ESPredMetaData *es_pred_metadata, int inflights)
{
    const Addr pc = es_pred_metadata->pc;
    const InstSeqNum seq_num = es_pred_metadata->seqNum;

    std::vector<uint32_t> index_each_way(ways);
    std::vector<uint32_t> tag_each_way(ways);
    for (int i = 0; i < ways; i++) {
        index_each_way[i] = pcHashToWayIndex(pc, i);
        tag_each_way[i] = pcHashToTag(pc, i);
    }

    if (debug::EStride) {
        std::string index_marker, tag_marker;
        for (int i = 0; i < ways; i++) {
            index_marker += std::to_string(index_each_way[i]) + " ";
            tag_marker += std::to_string(tag_each_way[i]) + " ";
        }

        DPRINTF(EStride,
                "[ESPredict] seq_num:%lu pc: %lX index each way: "
                "%s\n",
                seq_num, pc, index_marker);
        DPRINTF(EStride,
                "[ESPredict] seq_num:%lu pc: %lX tag each way: "
                "%s\n",
                seq_num, pc, tag_marker);
    }

    bool found = false;
    int way = 0;
    uint32_t index = 0;
    ESEntry entry_copy;
    for (int i = 0; i < ways; ++i) {
        const ESEntry &entry = esTables[i][index_each_way[i]];
        if (!compareTags(entry.tag, tag_each_way[i])) {
            found = true;
            way = i;
            index = index_each_way[i];
            entry_copy = entry;
            break;
        }
    }

    if (!found) {
        DPRINTF(EStride, "[ESPredict]=> seq_num:%lu pc:%lX not found in ES\n",
                seq_num, pc);
        return {false, 0};
    }

    DPRINTF(EStride,
            "[ESPredict][way: %d index: %u][confidence: %d  "
            "useful: %d lastValue: %lu]\n",
            way, index, entry_copy.confidence, entry_copy.useful,
            entry_copy.lastValue);

    uint64_t pred_value = static_cast<uint64_t>(
        static_cast<int64_t>(entry_copy.lastValue) +
        (inflights + 1) * extendStride(entry_copy.stride));

    if (entry_copy.confidence < confidenceThreshold) {
        DPRINTF(EStride,
                "[ESPredict]=> seq_num:%lu pc:%lX confidence not "
                "enough in ES[way: %d index: %u inflights: %d]\n",
                seq_num, pc, way, index, inflights);
        return {false, pred_value};
    }

    DPRINTF(EStride,
            "[ESPredict]=> seq_num:%lu pc:%lX get prediction in "
            "[way: %d index: %u inflights: %d]\n",
            seq_num, pc, way, index, inflights);
    return {true, pred_value};
}

VPResult
EStride::valuePredict(VPPredMetaData *pred_metadata)
{
    auto *es_pred_metadata = dynamic_cast<ESPredMetaData *>(pred_metadata);
    gem5_assert(es_pred_metadata,
                "EStride needs ESPredMetaData (use VPDataStructFactory)");
    gem5_assert(es_pred_metadata->tid >= 0 &&
                    es_pred_metadata->tid < inflightWindows.size(),
                "Invalid thread id %d", es_pred_metadata->tid);

    // value prediction
    int inflights = inflightWindows[es_pred_metadata->tid].addToInflightWindow(
        es_pred_metadata->pc);
    esstats.inflightSH.sample(inflights, 1);

    return doPredict(es_pred_metadata, inflights);
}

void
EStride::updateValuePredictor(VPUpdateMetaData *update_metadata)
{
    auto *es_update_metadata =
        dynamic_cast<ESUpdateMetaData *>(update_metadata);
    gem5_assert(es_update_metadata,
                "EStride needs ESUpdateMetaData (use VPDataStructFactory)");
    gem5_assert(es_update_metadata->tid >= 0 &&
                    es_update_metadata->tid < inflightWindows.size(),
                "Invalid thread id %d", es_update_metadata->tid);

    const Addr pc = es_update_metadata->pc;
    const InstSeqNum seq_num = es_update_metadata->seqNum;
    const RegVal actual_value = es_update_metadata->actualValue;

    // the first step update inflights window
    inflightWindows[es_update_metadata->tid].removeFromWindow(pc, seq_num);

    // Given the nature of the current hash method, the same PC gets the
    // same hash value every time it is computed. So instead of storing
    // the hash value in dyninst, we now compute it each time it is used.
    std::vector<uint32_t> index_each_way(ways);
    std::vector<uint32_t> tag_each_way(ways);
    for (int i = 0; i < ways; i++) {
        index_each_way[i] = pcHashToWayIndex(pc, i);
        tag_each_way[i] = pcHashToTag(pc, i);
    }

    if (debug::EStride) {
        std::string index_marker, tag_marker;
        for (int i = 0; i < ways; i++) {
            index_marker += std::to_string(index_each_way[i]) + " ";
            tag_marker += std::to_string(tag_each_way[i]) + " ";
        }

        DPRINTF(EStride,
                "[ESUpdate] seq_num:%lu pc: %lX index each way: "
                "%s\n",
                seq_num, pc, index_marker);
        DPRINTF(EStride, "[ESUpdate] seq_num:%lu pc: %lX tag each way: %s\n",
                seq_num, pc, tag_marker);
    }

    // try to find
    bool found = false;
    int way = 0;
    uint32_t index = 0;
    for (int i = 0; i < ways; ++i) {
        const ESEntry &entry = esTables[i][index_each_way[i]];
        // todo maybe change the occupied
        if (!compareTags(entry.tag, tag_each_way[i])) {
            found = true;
            way = i;
            index = index_each_way[i];
            break;
        }
    }

    if (found) {
        // update
        ESEntry &entry = esTables[way][index];
        DPRINTF(EStride,
                "[way: %d index: %u][confidence: %d  useful: %d "
                "lastValue: %lu]\n",
                way, index, entry.confidence, entry.useful, entry.lastValue);

        // update stride and judge is mispredict, and update lastValue
        DPRINTF(EStride,
                "activate value - last value: %lu-%lu, appear "
                "before: %s \n",
                actual_value, entry.lastValue,
                entry.notFirstAppear ? "not" : "yes");
        bool misprediction =
            actual_value !=
            static_cast<uint64_t>(static_cast<int64_t>(entry.lastValue) +
                                  extendStride(entry.stride));
        int64_t actual_stride = actual_value - entry.lastValue;
        entry.lastValue = actual_value;

        if (entry.notFirstAppear) {
            DPRINTF(EStride, "activate stride - entry stride = %d - %d \n",
                    actual_stride, entry.stride);
            if (!misprediction) {
                DPRINTF(EStride, "right stride\n");
                esstats.strideEquals[way][index]++;

                // mark down some instruction message
                auto fluent_it = fluentInstructions.find(pc);
                if (fluent_it == fluentInstructions.end()) {
                    fluentInstructions[pc] = {
                        1, std::string(es_update_metadata->disas)};
                } else {
                    fluent_it->second.first += 1;
                }

                UpdateConfDecision decision =
                    decideToUpdate(es_update_metadata, actual_stride);
                if (decision.first) {
                    entry.confidence = std::min(
                        maxConfidence, entry.confidence + decision.second);
                }

                if (decision.first && entry.useful < 3) {
                    entry.useful++;
                }

                if (entry.confidence >= confidenceThreshold) {
                    entry.useful = 3;
                }
            } else {
                // misprediction
                // update confidence and useful
                DPRINTF(EStride, "error stride\n");
                esstats.strideNotEquals[way][index]++;
                int conf_dec = (1 << ((logMaxConfidence + 1) / 2));
                if (entry.confidence - conf_dec > 0) {
                    entry.confidence -= conf_dec;
                } else {
                    entry.confidence = 0;
                    entry.useful = 0;
                }
                entry.notFirstAppear = 0;
            }
        } else {
            DPRINTF(EStride,
                    "[ESFirstStride]before stride: %d => after "
                    "stride: %d\n",
                    entry.stride, actual_stride);
            entry.stride = actual_stride;
            entry.notFirstAppear++;
        }

    } else {
        DPRINTF(EStride, "try to allocate new entry\n");

        // random find begin of the way-number to find allocate entry
        int way_begin = rng->random<uint32_t>() % ways;

        // the entry have no stride at first allocate time

        // first find no confidence
        for (int i = 0; i < ways; ++i) {
            ESEntry &entry = esTables[way_begin][index_each_way[way_begin]];
            if (entry.confidence == 0) {
                DPRINTF(EStride,
                        "allocate by confidence: [way: %d index: "
                        "%u] \n",
                        way_begin, index_each_way[way_begin]);
                esstats.allocate[way_begin][index_each_way[way_begin]]++;
                entry.tag = tag_each_way[way_begin];
                entry.confidence = 1;
                entry.stride = 0;
                entry.lastValue = actual_value;
                entry.useful = 0;
                entry.notFirstAppear = 0;
                return;
            }
            way_begin = (way_begin + 1) % ways;
        }

        // second find not useful
        for (int i = 0; i < ways; ++i) {
            ESEntry &entry = esTables[way_begin][index_each_way[way_begin]];
            if (entry.useful == 0) {
                DPRINTF(EStride, "allocate by useful: [way: %d index: %u] \n",
                        way_begin, index_each_way[way_begin]);
                esstats.allocate[way_begin][index_each_way[way_begin]]++;
                entry.tag = tag_each_way[way_begin];
                entry.confidence = 1;
                entry.stride = 0;
                entry.lastValue = actual_value;
                entry.useful = 0;
                entry.notFirstAppear = 0;
                return;
            }
            way_begin = (way_begin + 1) % ways;
        }

        // can't allocate, just random dec some useful count
        ESEntry &entry = esTables[way_begin][index_each_way[way_begin]];
        DPRINTF(EStride, "try dec useful \n");
        if (tryDecUseful(entry) == 0) {
            DPRINTF(EStride, "[dec useful count]=> way: %d index: %d\n",
                    way_begin, index_each_way[way_begin]);
            entry.useful -= 1;
        }
    }
}

void
EStride::specUpdateValuePredictor(VPSpecUpdateMetaData *spec_update_metadata)
{
    gem5_assert(spec_update_metadata,
                "Value predictor needs speculative update metadata");
}

void
EStride::squash(InstSeqNum seq_num, ThreadID tid)
{
    gem5_assert(tid >= 0 && tid < inflightWindows.size(),
                "Invalid thread id %d", tid);
    inflightWindows[tid].squash(seq_num);
}

void
EStride::drainSanityCheck() const
{
    // Once the CPU has drained, every predicted instruction has either
    // committed (and left its window) or been squashed (and cleared it).
    for (ThreadID tid = 0; tid < inflightWindows.size(); ++tid) {
        [[maybe_unused]] const auto &window = inflightWindows[tid];
        gem5_assert(window.empty(),
                    "[tid:%d] EStride in-flight window not empty after "
                    "drain (%d entries)",
                    tid, window.windowActiveCount);
    }
}

void
EStride::resetInflightState()
{
    for (auto &window : inflightWindows) {
        window.reset();
    }
}

} // namespace valuepred

} // namespace gem5
