/*
** NetXMS - Network Management System
** This file is distributed under the GNU General Public License, version 2
** or (at your option) any later version.
*/
#ifndef _lldp_identity_h_
#define _lldp_identity_h_

#include <nms_util.h>
#include <nxsnmp.h>
#include <map>
#include <vector>

/**
 * Decode LLDP networkAddress chassis ID: IANA family byte plus address bytes.
 */
static inline InetAddress DecodeLLDPNetworkAddress(const BYTE *id, size_t length)
{
   if ((id == nullptr) || (length == 0))
      return InetAddress();
   if ((id[0] == 1) && (length == 5))
      return InetAddress((static_cast<uint32_t>(id[1]) << 24) | (static_cast<uint32_t>(id[2]) << 16) |
                         (static_cast<uint32_t>(id[3]) << 8) | static_cast<uint32_t>(id[4]));
   if ((id[0] == 2) && (length == 17))
      return InetAddress(id + 1);
   return InetAddress();
}

/**
 * Decode a binary or textual MAC identifier without using it as an IP address.
 */
static inline MacAddress DecodeLLDPMacAddress(const BYTE *id, size_t length)
{
   if (id == nullptr)
      return MacAddress();
   MacAddress mac;
   if ((length == 6) || (length == 8))
   {
      mac = MacAddress(id, length);
   }
   else if ((length >= 12) && (length <= 23) && (memchr(id, 0, length) == nullptr))
   {
      char text[24];
      memcpy(text, id, length);
      text[length] = 0;
      mac = MacAddress::parse(text);
   }
   return (mac.isValid() && !mac.isBroadcast() && !mac.isMulticast()) ? mac : MacAddress();
}

using LLDPRowKey = std::vector<uint32_t>;
using LLDPManagementAddressTable = std::map<LLDPRowKey, std::vector<InetAddress>>;

/** Full neighbor row index, including the V2 destination-address index. */
static inline LLDPRowKey LLDPRemoteRowKey(const SNMP_ObjectId& oid, bool v2)
{
   const size_t start = v2 ? 13 : 11;
   const size_t count = v2 ? 4 : 3;
   if (oid.length() != start + count)
      return LLDPRowKey();
   return LLDPRowKey(oid.value() + start, oid.value() + start + count);
}

/** Decode a management address from an lldpRemManAddrIfSubtype instance OID. */
static inline bool DecodeLLDPManagementAddress(const SNMP_ObjectId& oid, bool v2, LLDPRowKey *row, InetAddress *address)
{
   const SNMP_ObjectId prefix = v2 ? SNMP_ObjectId({1,3,111,2,802,1,1,13,1,4,2,1,3}) :
                                    SNMP_ObjectId({1,0,8802,1,1,2,1,4,2,1,3});
   const size_t start = prefix.length();
   const size_t familyIndex = start + (v2 ? 4 : 3);
   if (!oid.startsWith(prefix) || (oid.length() < familyIndex + 2))
      return false;
   const uint32_t family = oid.getElement(familyIndex);
   const uint32_t length = oid.getElement(familyIndex + 1);
   if (!((family == 1 && length == 4) || (family == 2 && length == 16)) ||
       (oid.length() != familyIndex + 2 + length))
      return false;
   BYTE bytes[17];
   bytes[0] = static_cast<BYTE>(family);
   for(size_t i = 0; i < length; i++)
   {
      const uint32_t octet = oid.getElement(familyIndex + 2 + i);
      if (octet > 255)
         return false;
      bytes[i + 1] = static_cast<BYTE>(octet);
   }
   InetAddress decoded = DecodeLLDPNetworkAddress(bytes, length + 1);
   if (!decoded.isValidUnicast())
      return false;
   *row = LLDPRowKey(oid.value() + start, oid.value() + familyIndex);
   *address = decoded;
   return true;
}

/** Prefer stronger identity, then a stable object/interface tie-break. */
static inline bool PreferLLDPLink(bool aZone, int aRank, uint32_t aNode, uint32_t aIf,
      bool bZone, int bRank, uint32_t bNode, uint32_t bIf)
{
   if (aZone != bZone)
      return aZone;
   if (aRank != bRank)
      return aRank < bRank;
   if (aNode != bNode)
      return aNode < bNode;
   return aIf < bIf;
}

#endif
