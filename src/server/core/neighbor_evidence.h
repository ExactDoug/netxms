/*
** NetXMS - Network Management System
** Distributed under the GNU General Public License, version 2 or later.
*/
#ifndef _neighbor_evidence_h_
#define _neighbor_evidence_h_

#include <nms_util.h>
#include <nxsnmp.h>

/** LLDP BITS numbering is MSB first; telephone is bit 5. */
static inline bool LLDPTelephone(const SNMP_Variable *value)
{
   return (value != nullptr) && (value->getType() == ASN_OCTET_STRING) &&
      (value->getValueLength() > 0) && ((value->getValue()[0] & 0x04) != 0);
}

/** LLDP-MED endpoint class III is a communications device. */
static inline bool MEDTelephone(const SNMP_Variable *value)
{
   return (value != nullptr) && (value->getType() == ASN_INTEGER) && (value->getValueAsUInt() == 3);
}

/** CDP capability word is transmitted as four network-order octets. */
static inline bool CDPTelephone(const SNMP_Variable *value)
{
   return (value != nullptr) && (value->getType() == ASN_OCTET_STRING) &&
      (value->getValueLength() == 4) && ((value->getValue()[3] & 0x80) != 0);
}

/** Get one optional field from a walk cache. Only exact, correctly typed replies are accepted. */
static inline const SNMP_Variable *NeighborCachedField(const StringObjectMap<SNMP_Variable>& cache, const SNMP_ObjectId& oid)
{
   TCHAR key[MAX_OID_LEN * 6];
   return cache.get(oid.toString(key, MAX_OID_LEN * 6));
}

static inline void CacheNeighborField(SNMP_Transport *snmp, StringObjectMap<SNMP_Variable>& cache,
      const SNMP_ObjectId& oid, unsigned int& budget)
{
   if ((budget == 0) || (NeighborCachedField(cache, oid) != nullptr))
      return;
   budget--;
   SNMP_Variable value;
   uint32_t rc = SnmpGetVariable(snmp, oid, &value);
   if ((rc == SNMP_ERR_SUCCESS) && value.getName().equals(oid) &&
       ((value.getType() == ASN_INTEGER) || (value.getType() == ASN_OCTET_STRING)))
   {
      TCHAR key[MAX_OID_LEN * 6];
      cache.set(oid.toString(key, MAX_OID_LEN * 6), new SNMP_Variable(std::move(value)));
   }
   else if (rc != SNMP_ERR_NO_OBJECT)
   {
      budget = 0; // do not repeat transport failures
   }
}

/** Accept bounded printable inventory strings, never truncate identifiers. */
static inline String NeighborInventoryText(const SNMP_Variable *value, size_t maxLength)
{
   if ((value == nullptr) || (value->getType() != ASN_OCTET_STRING) ||
       (value->getValueLength() == 0) || (value->getValueLength() > maxLength))
      return String();
   for(size_t i = 0; i < value->getValueLength(); i++)
      if ((value->getValue()[i] < 32) || (value->getValue()[i] == 127))
         return String();
   TCHAR buffer[256];
   value->getValueAsString(buffer, 256);
   Trim(buffer);
   return String(buffer);
}

#endif
