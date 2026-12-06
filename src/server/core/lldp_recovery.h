/*
** NetXMS - Network Management System
** This file is distributed under the GNU General Public License, version 2
** or (at your option) any later version.
*/

#ifndef _lldp_recovery_h_
#define _lldp_recovery_h_

#include <nms_util.h>
#include <nxsnmp.h>
#include <set>
#include <vector>

struct LLDPRecoveryStats
{
   unsigned int rows = 0;
   unsigned int missing = 0;
   unsigned int recovered = 0;
   unsigned int absent = 0;
};

/**
 * Recover missing fields from rows observed in a successful remote-table walk.
 * Exact GET is used only for a cache miss. A single-varbind GET also works
 * with SNMPv1, where an absent variable would fail an entire multi-GET.
 * Stop recovery after a transport/agent error or a bounded number of GETs.
 * Nonstandard index layouts remain available in the original cache.
 */
template<typename GetVariable> LLDPRecoveryStats RecoverLLDPRemoteTable(
      StringObjectMap<SNMP_Variable>& cache, bool v2, GetVariable getVariable)
{
   const SNMP_ObjectId root = v2 ? SNMP_ObjectId({1,3,111,2,802,1,1,13,1,4,1,1}) :
                                  SNMP_ObjectId({1,0,8802,1,1,2,1,4,1,1});
   const size_t column = root.length();
   const size_t length = column + (v2 ? 5 : 4);
   const uint32_t offset = v2 ? 1 : 0;
   std::set<std::vector<uint32_t>> rows;
   StringList keys = cache.keys();
   for(int i = 0; i < keys.size(); i++)
   {
      const SNMP_ObjectId& oid = cache.get(keys.get(i))->getName();
      if ((oid.length() != length) || !oid.startsWith(root))
         continue;
      std::vector<uint32_t> row(oid.value(), oid.value() + length);
      row[column] = 0;
      rows.insert(std::move(row));
   }

   LLDPRecoveryStats stats;
   stats.rows = static_cast<unsigned int>(rows.size());
   unsigned int requests = 0;
   bool stopped = false;
   // Recover required identity fields across all rows before optional fields.
   const uint32_t fields[] = {5, 4, 6, 7, 9, 8};
   for(uint32_t field : fields)
   {
      for(auto row : rows)
      {
         row[column] = field + offset;
         SNMP_ObjectId oid(row.data(), row.size());
         TCHAR key[MAX_OID_LEN * 6];
         oid.toString(key, MAX_OID_LEN * 6);
         if (cache.get(key) != nullptr)
            continue;

         stats.missing++;
         // Limit work on agents with many sparse rows or which refuse exact GET.
         if (stopped || (requests >= 512))
            continue;
         requests++;
         SNMP_Variable value;
         uint32_t rc = getVariable(oid, &value);
         if ((rc == SNMP_ERR_SUCCESS) && value.getName().equals(oid) &&
             (value.getType() != ASN_NULL) && (value.getType() != ASN_NO_SUCH_OBJECT) &&
             (value.getType() != ASN_NO_SUCH_INSTANCE) && (value.getType() != ASN_END_OF_MIBVIEW))
         {
            cache.set(key, new SNMP_Variable(std::move(value)));
            stats.recovered++;
         }
         else if (rc == SNMP_ERR_NO_OBJECT)
         {
            stats.absent++;
         }
         else
         {
            // An unknown result is not evidence of absence. Retain the walk
            // and avoid repeating slow or unsupported requests for this table.
            stopped = true;
         }
      }
   }
   return stats;
}

#endif
