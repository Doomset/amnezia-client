#include "tunnelcrashblock.h"

namespace {
constexpr GUID ipv4Block = {0xb62de18f, 0x589e, 0x4b70, {0x83, 0x82, 0x69, 0xc9, 0x9a, 0x6a, 0x16, 0xa6}};
constexpr GUID ipv6Block = {0xf56b81db, 0x72de, 0x460a, {0x91, 0xae, 0x7d, 0xd0, 0xa1, 0x6c, 0x96, 0x14}};

DWORD configureBlock(HANDLE engine, const GUID &sublayer, const GUID &key, const GUID &layer, bool enabled)
{
    if (!enabled) {
        const DWORD result = FwpmFilterDeleteByKey0(engine, &key);
        return result == FWP_E_FILTER_NOT_FOUND ? ERROR_SUCCESS : result;
    }

    FWPM_FILTER_CONDITION0 outsideLoopback{};
    outsideLoopback.fieldKey = FWPM_CONDITION_FLAGS;
    outsideLoopback.matchType = FWP_MATCH_FLAGS_NONE_SET;
    outsideLoopback.conditionValue.type = FWP_UINT32;
    outsideLoopback.conditionValue.uint32 = FWP_CONDITION_FLAG_IS_LOOPBACK;

    FWPM_FILTER0 block{};
    block.filterKey = key;
    block.displayData.name = const_cast<wchar_t *>(L"AmneziaVPN tunnel crash protection");
    block.layerKey = layer;
    block.subLayerKey = sublayer;
    block.action.type = FWP_ACTION_BLOCK;
    UINT64 weight = 0;
    block.weight.type = FWP_UINT64;
    block.weight.uint64 = &weight;
    block.numFilterConditions = 1;
    block.filterCondition = &outsideLoopback;
    const DWORD result = FwpmFilterAdd0(engine, &block, nullptr, nullptr);
    return result == FWP_E_ALREADY_EXISTS ? ERROR_SUCCESS : result;
}
}

DWORD amnezia::setTunnelCrashBlock(const GUID &sublayer, bool ipv4, bool ipv6)
{
    HANDLE engine = nullptr;
    DWORD result = FwpmEngineOpen0(nullptr, RPC_C_AUTHN_WINNT, nullptr, nullptr, &engine);
    if (result != ERROR_SUCCESS) {
        return result;
    }
    result = FwpmTransactionBegin0(engine, 0);
    if (result == ERROR_SUCCESS) {
        result = configureBlock(engine, sublayer, ipv4Block, FWPM_LAYER_ALE_AUTH_CONNECT_V4, ipv4);
        if (result == ERROR_SUCCESS) {
            result = configureBlock(engine, sublayer, ipv6Block, FWPM_LAYER_ALE_AUTH_CONNECT_V6, ipv6);
        }
        if (result == ERROR_SUCCESS) {
            result = FwpmTransactionCommit0(engine);
        } else {
            FwpmTransactionAbort0(engine);
        }
    }
    FwpmEngineClose0(engine);
    return result;
}
