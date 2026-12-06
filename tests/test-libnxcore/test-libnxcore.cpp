/*
** NetXMS - Network Management System
** Copyright (C) 2003-2026 Raden Solutions
**
** This program is free software; you can redistribute it and/or modify
** it under the terms of the GNU General Public License as published by
** the Free Software Foundation; either version 2 of the License, or
** (at your option) any later version.
**
** This program is distributed in the hope that it will be useful,
** but WITHOUT ANY WARRANTY; without even the implied warranty of
** MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
** GNU General Public License for more details.
**
** You should have received a copy of the GNU General Public License
** along with this program; if not, write to the Free Software
** Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
**
** File: test-libnxcore.cpp
**
** Unit test runner for server core library (libnxcore). Only utility and supplemental
** functions and classes that do not depend on an initialized server (database
** connection pool, loaded objects, user database, configuration cache) belong here.
** Tests that need a running server go to the test-server launcher.
**
**/

#include <nms_common.h>
#include <nms_util.h>
#include <nxcpapi.h>
#include <nms_core.h>
#include <testtools.h>
#include "../../src/server/core/lldp_recovery.h"
#include "../../src/server/core/lldp_identity.h"
#include "../../src/server/core/neighbor_evidence.h"

void TestAICheckLogic();
void TestAIMemoryPromptBlock();
void TestObjectIndex();
void TestPhysicalPlacement();
void TestSplitCommandLine();
void TestOpenSshKeyParser();


/**
 * Simulate the observed ICX sparse walk, where only one of twenty system
 * names is returned and six neighbors genuinely have no name.
 */
static void TestLLDPRecovery()
{
   for(bool v2 : {false, true})
   {
      StartTest(v2 ? _T("LLDP v2 sparse remote table recovery") : _T("LLDP sparse remote table recovery"));
      const uint32_t offset = v2 ? 1 : 0;
      const size_t column = v2 ? 12 : 10;
      StringObjectMap<SNMP_Variable> cache(Ownership::True);
      auto makeOid = [v2, offset](uint32_t field, uint32_t row)
      {
         return v2 ? SNMP_ObjectId({1,3,111,2,802,1,1,13,1,4,1,1,field+offset,0,row,0,1}) :
                     SNMP_ObjectId({1,0,8802,1,1,2,1,4,1,1,field,0,row,1});
      };
      auto insert = [&cache](const SNMP_ObjectId& oid)
      {
         auto value = new SNMP_Variable(oid);
         value->setValueFromString(ASN_OCTET_STRING, _T("walked"));
         TCHAR key[MAX_OID_LEN * 6];
         cache.set(oid.toString(key, MAX_OID_LEN * 6), value);
      };
      for(uint32_t row = 1; row <= 26; row++)
         for(uint32_t field : {4U, 5U, 6U, 7U})
            insert(makeOid(field, row));
      insert(makeOid(9, 1));
      unsigned int requests = 0;
      auto stats = RecoverLLDPRemoteTable(cache, v2,
         [column, offset, &requests](const SNMP_ObjectId& oid, SNMP_Variable *value) -> uint32_t
         {
            requests++;
            if ((oid.getElement(column) != 9 + offset) || (oid.getElement(column + 2) > 20))
               return SNMP_ERR_NO_OBJECT;
            *value = SNMP_Variable(oid);
            value->setValueFromString(ASN_OCTET_STRING, _T("recovered"));
            return SNMP_ERR_SUCCESS;
         });
      AssertEquals(stats.rows, 26U);
      AssertEquals(stats.missing, 51U);
      AssertEquals(stats.recovered, 19U);
      AssertEquals(stats.absent, 32U);
      AssertEquals(requests, 51U);
      TCHAR key[MAX_OID_LEN * 6];
      AssertNotNull(cache.get(makeOid(9, 20).toString(key, MAX_OID_LEN * 6)));
      AssertNull(cache.get(makeOid(9, 21).toString(key, MAX_OID_LEN * 6)));
      EndTest();

      StartTest(_T("LLDP complete table needs no GETs"));
      for(uint32_t row = 1; row <= 26; row++)
      {
         insert(makeOid(8, row));
         insert(makeOid(9, row));
      }
      stats = RecoverLLDPRemoteTable(cache, v2, [](const SNMP_ObjectId&, SNMP_Variable*) -> uint32_t
         {
            Assert(false);
            return SNMP_ERR_TIMEOUT;
         });
      AssertEquals(stats.missing, 0U);
      EndTest();

      StartTest(_T("LLDP recovery stops on timeout and retains walked values"));
      StringObjectMap<SNMP_Variable> sparse(Ownership::True);
      auto oid = makeOid(5, 1);
      sparse.set(oid.toString(key, MAX_OID_LEN * 6), new SNMP_Variable(oid));
      requests = 0;
      stats = RecoverLLDPRemoteTable(sparse, v2,
         [&requests](const SNMP_ObjectId&, SNMP_Variable*) -> uint32_t
         {
            requests++;
            return SNMP_ERR_TIMEOUT;
         });
      AssertEquals(requests, 1U);
      AssertEquals(stats.missing, 5U);
      AssertEquals(stats.recovered, 0U);
      AssertEquals(stats.absent, 0U);
      AssertEquals(sparse.size(), 1);
      EndTest();
   }
}


static void TestLLDPIdentity()
{
   StartTest(_T("LLDP network-address chassis ID decoding"));
   const BYTE ipv4[] = {1, 192, 0, 2, 14};
   Assert(DecodeLLDPNetworkAddress(ipv4, sizeof(ipv4)).equals(InetAddress::parse(_T("192.0.2.14"))));
   const BYTE ipv6[] = {2, 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
   Assert(DecodeLLDPNetworkAddress(ipv6, sizeof(ipv6)).equals(InetAddress::parse(_T("2001:db8::1"))));
   AssertFalse(DecodeLLDPNetworkAddress(ipv4, 4).isValid());
   AssertFalse(DecodeLLDPNetworkAddress(ipv6, 16).isValid());
   AssertFalse(DecodeLLDPNetworkAddress(ipv4, 1).isValid());
   AssertFalse(DecodeLLDPNetworkAddress(nullptr, 0).isValid());
   const BYTE longV4[] = {1, 192, 0, 2, 14, 0};
   AssertFalse(DecodeLLDPNetworkAddress(longV4, sizeof(longV4)).isValid());
   const BYTE unknown[] = {6, 192, 0, 2, 14};
   AssertFalse(DecodeLLDPNetworkAddress(unknown, sizeof(unknown)).isValid());
   EndTest();

   StartTest(_T("LLDP port MAC decoding"));
   const BYTE raw[] = {0, 0, 0x5e, 0, 0x53, 0x0e};
   const char text[] = "00:00:5e:00:53:0e";
   Assert(DecodeLLDPMacAddress(raw, sizeof(raw)).equals(MacAddress(raw, sizeof(raw))));
   Assert(DecodeLLDPMacAddress(reinterpret_cast<const BYTE*>(text), sizeof(text) - 1).equals(MacAddress(raw, sizeof(raw))));
   const BYTE multicast[] = {1, 0, 0x5e, 0, 0, 1};
   AssertFalse(DecodeLLDPMacAddress(multicast, sizeof(multicast)).isValid());
   AssertFalse(DecodeLLDPMacAddress(raw, 5).isValid());
   EndTest();
}

static void TestLLDPManagementAddresses()
{
   StartTest(_T("LLDP management address indexes and row correlation"));
   LLDPRowKey row;
   InetAddress address;
   Assert(DecodeLLDPManagementAddress(SNMP_ObjectId({1,0,8802,1,1,2,1,4,2,1,3,0,17,2,1,4,192,0,2,14}), false, &row, &address));
   Assert(address.equals(InetAddress::parse(_T("192.0.2.14"))));
   Assert(row == LLDPRemoteRowKey(SNMP_ObjectId({1,0,8802,1,1,2,1,4,1,1,5,0,17,2}), false));
   Assert(DecodeLLDPManagementAddress(SNMP_ObjectId({1,3,111,2,802,1,1,13,1,4,2,1,3,0,17,4,2,2,16,32,1,13,184,0,0,0,0,0,0,0,0,0,0,0,1}), true, &row, &address));
   Assert(address.equals(InetAddress::parse(_T("2001:db8::1"))));
   Assert(row == LLDPRemoteRowKey(SNMP_ObjectId({1,3,111,2,802,1,1,13,1,4,1,1,6,0,17,4,2}), true));
   Assert(row != LLDPRemoteRowKey(SNMP_ObjectId({1,3,111,2,802,1,1,13,1,4,1,1,6,0,17,5,2}), true));
   AssertFalse(DecodeLLDPManagementAddress(SNMP_ObjectId({1,0,8802,1,1,2,1,4,2,1,3,0,17,2,1,4,192,0,2}), false, &row, &address));
   AssertFalse(DecodeLLDPManagementAddress(SNMP_ObjectId({1,0,8802,1,1,2,1,4,2,1,3,0,17,2,1,4,192,256,2,14}), false, &row, &address));
   AssertFalse(DecodeLLDPManagementAddress(SNMP_ObjectId({1,0,8802,1,1,2,1,4,2,1,3,0,17,2,2,16,254,128,0,0,0,0,0,0,0,0,0,0,0,0,0,1}), false, &row, &address));
   EndTest();
}

static void TestPhoneEvidence()
{
   StartTest(_T("Phone evidence from remote LLDP/CDP/MED capabilities"));
   SNMP_Variable value;
   value.setValueFromString(ASN_INTEGER, _T("3"));
   Assert(MEDTelephone(&value));
   AssertFalse(LLDPTelephone(&value));
   value.setValueFromString(ASN_INTEGER, _T("4"));
   AssertFalse(MEDTelephone(&value));
   AssertFalse(CDPTelephone(&value));
   AssertFalse(MEDTelephone(nullptr));
   AssertFalse(LLDPTelephone(nullptr));
   AssertFalse(CDPTelephone(nullptr));
   EndTest();
}

/**
 * main()
 */
int main(int argc, char *argv[])
{
   InitNetXMSProcess(true);

#ifdef _WIN32
   WSADATA wsaData;
   WSAStartup(MAKEWORD(2, 2), &wsaData);
#endif

   TestAICheckLogic();
   TestAIMemoryPromptBlock();
   TestObjectIndex();
   TestPhysicalPlacement();
   TestSplitCommandLine();
   TestOpenSshKeyParser();
   TestLLDPRecovery();
   TestLLDPIdentity();
   TestLLDPManagementAddresses();
   TestPhoneEvidence();
   StartTest(_T("Neighbor inventory string validation"));
   SNMP_Variable inventory;
   inventory.setValueFromString(ASN_OCTET_STRING, _T("  Model  "));
   Assert(!_tcscmp(NeighborInventoryText(&inventory, 127).cstr(), _T("Model")));
   Assert(NeighborInventoryText(&inventory, 3).isEmpty());
   inventory.setValueFromString(ASN_INTEGER, _T("3"));
   Assert(NeighborInventoryText(&inventory, 127).isEmpty());
   Assert(NeighborInventoryText(nullptr, 127).isEmpty());
   EndTest();
   StartTest(_T("LLDP stable link preference"));
   Assert(PreferLLDPLink(true, 5, 20, 1, false, 0, 10, 1));
   Assert(PreferLLDPLink(true, 2, 20, 1, true, 4, 10, 1));
   Assert(PreferLLDPLink(true, 2, 10, 2, true, 2, 20, 1));
   Assert(PreferLLDPLink(true, 2, 10, 1, true, 2, 10, 2));
   AssertFalse(PreferLLDPLink(true, 2, 10, 1, true, 2, 10, 1));
   EndTest();

   return 0;
}
