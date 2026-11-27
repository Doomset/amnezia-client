#include "platforms/windows/daemon/windowsroutemonitor.h"

#include <QtTest>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

namespace
{
    struct MockRoutes
    {
        std::vector<MIB_IPFORWARD_ROW2> routes;
        PIPFORWARD_CHANGE_CALLBACK callback = nullptr;
        PVOID context = nullptr;
        int tableReads = 0;
        int creates = 0;
        int deletes = 0;
        int failCreateAt = 0;
        bool failSnapshot = false;
    } state;

    MIB_IPFORWARD_ROW2 route(const QString &prefix, quint64 luid = 1, ULONG metric = 10)
    {
        const IPAddress address(prefix);
        MIB_IPFORWARD_ROW2 row {};
        row.InterfaceLuid.Value = luid;
        row.DestinationPrefix.PrefixLength = address.prefixLength();
        row.Protocol = MIB_IPPROTO_NETMGMT;
        row.Metric = metric;
        if (address.type() == QAbstractSocket::IPv6Protocol) {
            row.DestinationPrefix.Prefix.si_family = AF_INET6;
            const auto bytes = address.address().toIPv6Address();
            std::memcpy(row.DestinationPrefix.Prefix.Ipv6.sin6_addr.s6_addr, bytes.c, sizeof(bytes.c));
            row.NextHop.si_family = AF_INET6;
            row.NextHop.Ipv6.sin6_addr.s6_addr[15] = 1;
        } else {
            row.DestinationPrefix.Prefix.si_family = AF_INET;
            row.DestinationPrefix.Prefix.Ipv4.sin_addr.s_addr = htonl(address.address().toIPv4Address());
            row.NextHop.si_family = AF_INET;
            row.NextHop.Ipv4.sin_addr.s_addr = htonl(0xC6336401);
        }
        return row;
    }

    bool sameRoute(const MIB_IPFORWARD_ROW2 &left, const MIB_IPFORWARD_ROW2 &right)
    {
        return left.InterfaceLuid.Value == right.InterfaceLuid.Value
                && left.DestinationPrefix.PrefixLength == right.DestinationPrefix.PrefixLength
                && std::memcmp(&left.DestinationPrefix.Prefix, &right.DestinationPrefix.Prefix, sizeof(SOCKADDR_INET)) == 0
                && std::memcmp(&left.NextHop, &right.NextHop, sizeof(SOCKADDR_INET)) == 0;
    }

    void notifyChange()
    {
        if (state.callback) {
            auto changed = route("203.0.113.0/24");
            changed.Protocol = MIB_IPPROTO_OTHER;
            state.callback(state.context, &changed, MibParameterNotification);
        }
    }

    NETIO_STATUS WINAPI mockGetIpForwardTable2(ADDRESS_FAMILY family, PMIB_IPFORWARD_TABLE2 *out)
    {
        ++state.tableReads;
        if (state.failSnapshot) {
            return ERROR_ACCESS_DENIED;
        }
        std::vector<MIB_IPFORWARD_ROW2> rows;
        for (const auto &row : state.routes) {
            if (family == AF_UNSPEC || row.DestinationPrefix.Prefix.si_family == family) {
                rows.push_back(row);
            }
        }
        *out = static_cast<PMIB_IPFORWARD_TABLE2>(std::calloc(1,
                offsetof(MIB_IPFORWARD_TABLE2, Table) + sizeof(MIB_IPFORWARD_ROW2) * rows.size()));
        (*out)->NumEntries = static_cast<ULONG>(rows.size());
        std::copy(rows.begin(), rows.end(), (*out)->Table);
        return NO_ERROR;
    }

    NETIO_STATUS WINAPI mockGetIpInterfaceTable(ADDRESS_FAMILY family, PMIB_IPINTERFACE_TABLE *out)
    {
        const int count = family == AF_UNSPEC ? 2 : 1;
        *out = static_cast<PMIB_IPINTERFACE_TABLE>(std::calloc(1,
                offsetof(MIB_IPINTERFACE_TABLE, Table) + sizeof(MIB_IPINTERFACE_ROW) * count));
        (*out)->NumEntries = count;
        for (int index = 0; index < count; ++index) {
            auto &row = (*out)->Table[index];
            row.Family = family == AF_UNSPEC ? (index == 0 ? AF_INET : AF_INET6) : family;
            row.InterfaceLuid.Value = 1;
            row.Connected = TRUE;
            row.Metric = 10;
        }
        return NO_ERROR;
    }

    void WINAPI mockFreeMibTable(PVOID table)
    {
        std::free(table);
    }

    void WINAPI mockInitializeIpForwardEntry(PMIB_IPFORWARD_ROW2 row)
    {
        std::memset(row, 0, sizeof(*row));
    }

    NETIO_STATUS WINAPI mockCreateIpForwardEntry2(const MIB_IPFORWARD_ROW2 *row)
    {
        ++state.creates;
        if (state.failCreateAt == state.creates) {
            return ERROR_ACCESS_DENIED;
        }
        const auto found = std::find_if(state.routes.begin(), state.routes.end(),
                [&](const auto &existing) { return sameRoute(existing, *row); });
        if (found != state.routes.end()) {
            return ERROR_OBJECT_ALREADY_EXISTS;
        }
        state.routes.push_back(*row);
        notifyChange();
        return NO_ERROR;
    }

    NETIO_STATUS WINAPI mockDeleteIpForwardEntry2(const MIB_IPFORWARD_ROW2 *row)
    {
        ++state.deletes;
        const auto found = std::find_if(state.routes.begin(), state.routes.end(),
                [&](const auto &existing) { return sameRoute(existing, *row); });
        if (found == state.routes.end()) {
            return ERROR_NOT_FOUND;
        }
        state.routes.erase(found);
        notifyChange();
        return NO_ERROR;
    }

    NETIO_STATUS WINAPI mockNotifyRouteChange2(ADDRESS_FAMILY, PIPFORWARD_CHANGE_CALLBACK callback,
            PVOID context, BOOLEAN, HANDLE *handle)
    {
        state.callback = callback;
        state.context = context;
        *handle = reinterpret_cast<HANDLE>(1);
        return NO_ERROR;
    }

    NETIO_STATUS WINAPI mockCancelMibChangeNotify2(HANDLE)
    {
        state.callback = nullptr;
        state.context = nullptr;
        return NO_ERROR;
    }

    QList<IPAddress> prefixes(int count)
    {
        QList<IPAddress> result;
        for (int index = 0; index < count; ++index) {
            result.append(IPAddress(QString("10.70.%1.%2/32").arg(index / 256).arg(index % 256)));
        }
        return result;
    }
}

extern "C"
{
    decltype(&GetIpForwardTable2) __imp_GetIpForwardTable2 = &mockGetIpForwardTable2;
    decltype(&GetIpInterfaceTable) __imp_GetIpInterfaceTable = &mockGetIpInterfaceTable;
    decltype(&FreeMibTable) __imp_FreeMibTable = &mockFreeMibTable;
    decltype(&InitializeIpForwardEntry) __imp_InitializeIpForwardEntry = &mockInitializeIpForwardEntry;
    decltype(&CreateIpForwardEntry2) __imp_CreateIpForwardEntry2 = &mockCreateIpForwardEntry2;
    decltype(&DeleteIpForwardEntry2) __imp_DeleteIpForwardEntry2 = &mockDeleteIpForwardEntry2;
    decltype(&NotifyRouteChange2) __imp_NotifyRouteChange2 = &mockNotifyRouteChange2;
    decltype(&CancelMibChangeNotify2) __imp_CancelMibChangeNotify2 = &mockCancelMibChangeNotify2;
}

class TestWindowsRouteMonitor : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        state = {};
        state.routes = {route("0.0.0.0/0"), route("::/0")};
    }

    void largeBatchUsesOneSnapshot()
    {
        WindowsRouteMonitor monitor(2, nullptr);
        QVERIFY(monitor.addExclusionRoutes(prefixes(512)));
        QCOMPARE(state.tableReads, 1);
        QCOMPARE(state.creates, 512);
        QTRY_COMPARE_WITH_TIMEOUT(state.tableReads, 2, 500);
        QTest::qWait(100);
        QCOMPARE(state.tableReads, 2);
    }

    void concurrentNotificationsCoalesce()
    {
        WindowsRouteMonitor monitor(2, nullptr);
        std::vector<std::thread> workers;
        for (int thread = 0; thread < 4; ++thread) {
            workers.emplace_back([] {
                for (int index = 0; index < 512; ++index) {
                    notifyChange();
                }
            });
        }
        for (auto &worker : workers) {
            worker.join();
        }
        QTRY_COMPARE_WITH_TIMEOUT(state.tableReads, 1, 500);
        QTest::qWait(100);
        QCOMPARE(state.tableReads, 1);
    }

    void failedBatchRollsBack()
    {
        WindowsRouteMonitor monitor(2, nullptr);
        state.failCreateAt = 2;
        QVERIFY(!monitor.addExclusionRoutes(prefixes(3)));
        QCOMPARE(state.routes.size(), size_t(2));
        state.failCreateAt = 0;
        QVERIFY(monitor.addExclusionRoutes(prefixes(3)));
        QCOMPARE(state.routes.size(), size_t(5));
    }

    void mixedFamiliesUseSeparateSnapshots()
    {
        WindowsRouteMonitor monitor(2, nullptr);
        QVERIFY(monitor.addExclusionRoutes({IPAddress("203.0.113.0/24"), IPAddress("2001:db8:1::/48")}));
        QCOMPARE(state.tableReads, 2);
        QCOMPARE(state.creates, 2);
    }

    void equivalentForeignRouteSurvivesCleanup()
    {
        auto existing = route("203.0.113.0/24", 1, 0x5e72);
        state.routes.push_back(existing);
        WindowsRouteMonitor monitor(2, nullptr);
        QVERIFY(monitor.addExclusionRoute(IPAddress("203.0.113.0/24")));
        QCOMPARE(state.routes.size(), size_t(3));
        QVERIFY(monitor.deleteExclusionRoute(IPAddress("203.0.113.0/24")));
        QCOMPARE(state.deletes, 0);
        QCOMPARE(state.routes.size(), size_t(3));
    }

    void invalidPrefixFailsBeforeWindowsCalls()
    {
        WindowsRouteMonitor monitor(2, nullptr);
        QVERIFY(!monitor.addExclusionRoute(IPAddress("not-a-prefix")));
        QCOMPARE(state.tableReads, 0);
        QCOMPARE(state.creates, 0);
    }

    void bulkDeleteRefreshesCaptureOnce()
    {
        WindowsRouteMonitor monitor(2, nullptr);
        monitor.setDetaultRouteCapture(true);
        const auto list = prefixes(512);
        QVERIFY(monitor.addExclusionRoutes(list));
        QTest::qWait(100);
        state.tableReads = 0;
        state.deletes = 0;
        QVERIFY(monitor.deleteExclusionRoutes(list));
        QCOMPARE(state.tableReads, 1);
        QCOMPARE(state.deletes, 512);
        QCOMPARE(state.routes.size(), size_t(2));
    }

    void removingExclusionRestoresRouteCaptureImmediately()
    {
        state.routes.push_back(route("203.0.113.0/24"));
        WindowsRouteMonitor monitor(2, nullptr);
        monitor.setDetaultRouteCapture(true);
        monitor.routeChanged();
        QCOMPARE(state.routes.size(), size_t(4));
        QVERIFY(monitor.addExclusionRoute(IPAddress("203.0.113.0/24")));
        QCOMPARE(state.routes.size(), size_t(3));
        QVERIFY(monitor.deleteExclusionRoute(IPAddress("203.0.113.0/24")));
        QCOMPARE(state.routes.size(), size_t(4));
    }

    void failedRescanCanBeRetried()
    {
        WindowsRouteMonitor monitor(2, nullptr);
        state.failSnapshot = true;
        notifyChange();
        QTRY_COMPARE_WITH_TIMEOUT(state.tableReads, 1, 500);
        state.failSnapshot = false;
        notifyChange();
        QTRY_COMPARE_WITH_TIMEOUT(state.tableReads, 2, 500);
    }
};

QTEST_GUILESS_MAIN(TestWindowsRouteMonitor)
#include "testWindowsRouteMonitor.moc"
