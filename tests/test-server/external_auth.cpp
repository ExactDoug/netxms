/*
** NetXMS - Network Management System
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
** File: external_auth.cpp
**
**/

#include <nms_common.h>
#include <nms_util.h>
#include <nxcpapi.h>
#include <nms_core.h>
#include <nms_users.h>
#include <testtools.h>
#include "../../src/server/core/external_auth_native.h"

static void ModifyAccount(uint32_t id, json_t *json)
{
   json_t *oldData = nullptr;
   json_t *newData = nullptr;
   uint32_t rcc = ModifyUserDatabaseObjectFromJson(id, json, &oldData, &newData);
   json_decref(json);
   json_decref(oldData);
   json_decref(newData);
   AssertEquals(rcc, static_cast<uint32_t>(RCC_SUCCESS));
}

static void SetAccountFlag(uint32_t id, const char *flag, bool value)
{
   json_t *flags = json_object();
   json_object_set_new(flags, flag, json_boolean(value));
   json_t *json = json_object();
   json_object_set_new(json, "flags", flags);
   ModifyAccount(id, json);
}

static ExternalAuthId GuidBytes(const uuid& guid)
{
   ExternalAuthId bytes{};
   memcpy(bytes.data(), guid.getValue(), bytes.size());
   return bytes;
}

void TestExternalAuthAccount()
{
   StartTest(_T("External authentication: native ID and GUID account eligibility"));

   uint32_t idA, idB, group;
   AssertEquals(CreateNewUser(_T("external_user_a"), false, &idA), static_cast<uint32_t>(RCC_SUCCESS));
   AssertEquals(CreateNewUser(_T("external_user_b"), false, &idB), static_cast<uint32_t>(RCC_SUCCESS));
   AssertEquals(CreateNewUser(_T("external_group"), true, &group), static_cast<uint32_t>(RCC_SUCCESS));
   const uuid guidA = GetUserGuidById(idA);
   const uuid guidB = GetUserGuidById(idB);
   AssertFalse(guidA.isNull());
   AssertFalse(guidB.isNull());
   AssertFalse(guidA.equals(guidB));

   const ExternalAuthId provider = {{1}};
   const ExternalIdentityMap map({{provider, true}},
         {{provider, "user-a", {idA, GuidBytes(guidA)}}, {provider, "user-b", {idB, GuidBytes(guidB)}}});
   ExternalAuthAccount account{};
   const ExternalAuthResult validated = {ExternalAuthValidation::VALIDATED, "user-a", 0, 0};
   AssertTrue(ResolveExternalAuthAccount(map, provider, validated, account) == ExternalIdentityStatus::MAPPED);
   AssertEquals(account.userId, idA);
   const uuid mappedGuid(account.userGuid.data());

   AssertTrue(ValidateExternalAuthAccount(account.userId, mappedGuid));
   AssertTrue(ValidateExternalAuthAccount(idB, guidB));
   // A mismatched persisted account generation fails closed even when the ID
   // exists and the external assertion is valid.
   const ExternalIdentityMap stale({{provider, true}}, {{provider, "user-a", {idB, GuidBytes(guidA)}}});
   ExternalAuthAccount denied = account;
   AssertTrue(ResolveExternalAuthAccount(stale, provider, validated, denied) == ExternalIdentityStatus::ACCOUNT_INELIGIBLE);
   AssertEquals(denied.userId, static_cast<uint32_t>(0));
   AssertTrue(denied.userGuid == ExternalAuthId{});
   AssertFalse(ValidateExternalAuthAccount(idB, guidA));  // reused ID with different GUID
   AssertFalse(ValidateExternalAuthAccount(idA, guidB));
   AssertFalse(ValidateExternalAuthAccount(idA, uuid::NULL_UUID));
   AssertFalse(ValidateExternalAuthAccount(INVALID_UID, guidA));
   AssertFalse(ValidateExternalAuthAccount(0, GetUserGuidById(0)));
   AssertFalse(ValidateExternalAuthAccount(group, GetUserGuidById(group)));

   // Mapping an identity does not create membership or assign system rights.
   json_t *memberList = json_array();
   json_array_append_new(memberList, json_integer(idA));
   json_t *membership = json_object();
   json_object_set_new(membership, "members", memberList);
   json_object_set_new(membership, "systemRights", json_integer(SYSTEM_ACCESS_MANAGE_SCRIPTS));
   ModifyAccount(group, membership);
   AssertTrue(CheckUserMembership(idA, group));
   AssertFalse(CheckUserMembership(idB, group));
   const uint64_t rightsA = GetEffectiveSystemRights(idA);
   const uint64_t rightsB = GetEffectiveSystemRights(idB);
   AssertTrue((rightsA & SYSTEM_ACCESS_MANAGE_SCRIPTS) != 0);
   AssertTrue((rightsB & SYSTEM_ACCESS_MANAGE_SCRIPTS) == 0);
   AssertTrue(ResolveExternalAuthAccount(map, provider, validated, account) == ExternalIdentityStatus::MAPPED);
   const ExternalAuthResult validatedB = {ExternalAuthValidation::VALIDATED, "user-b", 0, 0};
   AssertTrue(ResolveExternalAuthAccount(map, provider, validatedB, account) == ExternalIdentityStatus::MAPPED);
   AssertEquals(account.userId, idB);
   AssertEquals(GetEffectiveSystemRights(idA), rightsA);
   AssertEquals(GetEffectiveSystemRights(idB), rightsB);
   AssertTrue(CheckUserMembership(idA, group));
   AssertFalse(CheckUserMembership(idB, group));

   // Renaming an account does not change its external identity binding.
   json_t *rename = json_object();
   json_object_set_new(rename, "name", json_string("external_user_renamed"));
   ModifyAccount(idA, rename);
   AssertTrue(ValidateExternalAuthAccount(idA, mappedGuid));

   // The same immutable binding must stop being eligible when native account
   // policy disallows interactive authentication, without changing user B.
   SetAccountFlag(idA, "disabled", true);
   AssertTrue(ResolveExternalAuthAccount(map, provider, validated, account) == ExternalIdentityStatus::ACCOUNT_INELIGIBLE);
   AssertEquals(account.userId, static_cast<uint32_t>(0));
   AssertTrue(account.userGuid == ExternalAuthId{});
   AssertFalse(ValidateExternalAuthAccount(idA, mappedGuid));
   AssertTrue(ValidateExternalAuthAccount(idB, guidB));
   SetAccountFlag(idA, "disabled", false);
   AssertTrue(ValidateExternalAuthAccount(idA, mappedGuid));
   SetAccountFlag(idA, "serviceAccount", true);
   AssertFalse(ValidateExternalAuthAccount(idA, mappedGuid));
   SetAccountFlag(idA, "serviceAccount", false);
   AssertTrue(ValidateExternalAuthAccount(idA, mappedGuid));
   SetAccountFlag(idA, "tokenAuthOnly", true);
   AssertFalse(ValidateExternalAuthAccount(idA, mappedGuid));
   SetAccountFlag(idA, "tokenAuthOnly", false);
   AssertTrue(ValidateExternalAuthAccount(idA, mappedGuid));
   AssertEquals(DeleteUserDatabaseObject(idA), static_cast<uint32_t>(RCC_SUCCESS));
   AssertTrue(ResolveExternalAuthAccount(map, provider, validated, account) == ExternalIdentityStatus::ACCOUNT_INELIGIBLE);
   AssertEquals(account.userId, static_cast<uint32_t>(0));
   AssertFalse(ValidateExternalAuthAccount(idA, mappedGuid));
   AssertTrue(ValidateExternalAuthAccount(idB, guidB));

   AssertEquals(DeleteUserDatabaseObject(idB), static_cast<uint32_t>(RCC_SUCCESS));
   AssertEquals(DeleteUserDatabaseObject(group), static_cast<uint32_t>(RCC_SUCCESS));
   EndTest();
}
