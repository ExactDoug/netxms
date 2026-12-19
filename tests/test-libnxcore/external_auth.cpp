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
#include <testtools.h>
#include "../../src/server/core/external_auth.h"

static const ExternalAuthId s_providerA = {{1}};
static const ExternalAuthId s_providerB = {{2}};
static const ExternalAuthId s_providerC = {{3}};
static const ExternalAuthAccount s_accountA = {101, {{11}}};
static const ExternalAuthAccount s_accountB = {102, {{12}}};

/**
 * Simulate a server-side protocol validator's normalized result.
 * These are mapping tests, not JWT or protocol validation tests.
 */
static ExternalAuthResult Validated(const std::string& subject)
{
   return {ExternalAuthValidation::VALIDATED, subject, 0, 0};
}

/**
 * Every failed lookup must clear a previously successful account output.
 */
static void ExpectDenied(const ExternalIdentityMap& map, const ExternalAuthId& provider,
      const ExternalAuthResult& assertion, ExternalIdentityStatus status)
{
   ExternalAuthAccount account = s_accountA;
   AssertTrue(map.resolve(provider, assertion, account) == status);
   AssertTrue(account.userId == 0);
   AssertTrue(account.userGuid == ExternalAuthId{});
}

static void TestProviderScope()
{
   StartTest(_T("External identity mapping: exact provider-scoped subject"));

   const ExternalIdentityMap map({{s_providerA, true}, {s_providerB, true}, {s_providerC, false}},
         {{s_providerA, "Subject", s_accountA}, {s_providerB, "Subject", s_accountB},
          {s_providerC, "Subject", s_accountA}});
   AssertTrue(map.isValid());

   ExternalAuthAccount account{};
   AssertTrue(map.resolve(s_providerA, Validated("Subject"), account) == ExternalIdentityStatus::MAPPED);
   AssertTrue(account.userId == s_accountA.userId);
   AssertTrue(account.userGuid == s_accountA.userGuid);
   AssertTrue(map.resolve(s_providerB, Validated("Subject"), account) == ExternalIdentityStatus::MAPPED);
   AssertTrue(account.userId == s_accountB.userId);
   AssertTrue(account.userGuid == s_accountB.userGuid);

   ExpectDenied(map, s_providerA, Validated("subject"), ExternalIdentityStatus::UNMAPPED);
   ExpectDenied(map, s_providerA, Validated("Subject "), ExternalIdentityStatus::UNMAPPED);
   ExpectDenied(map, s_providerA, Validated("Sub"), ExternalIdentityStatus::UNMAPPED);
   ExpectDenied(map, s_providerA, Validated("user@example.invalid"), ExternalIdentityStatus::UNMAPPED);
   ExpectDenied(map, s_providerC, Validated("Subject"), ExternalIdentityStatus::DISABLED_PROVIDER);
   ExpectDenied(map, {{4}}, Validated("Subject"), ExternalIdentityStatus::UNKNOWN_PROVIDER);
   ExpectDenied(map, {}, Validated("Subject"), ExternalIdentityStatus::UNKNOWN_PROVIDER);
   EndTest();
}

static void TestDenial()
{
   StartTest(_T("External identity mapping: validation and input failure"));

   const ExternalIdentityMap map({{s_providerA, true}}, {{s_providerA, "Subject", s_accountA}});
   ExternalAuthResult unvalidated;
   unvalidated.canonicalSubject = "Subject";
   ExpectDenied(map, s_providerA, unvalidated, ExternalIdentityStatus::VALIDATION_FAILED);
   ExpectDenied(map, s_providerA, {ExternalAuthValidation::REJECTED, "Subject", 0, 0},
         ExternalIdentityStatus::VALIDATION_FAILED);
   ExpectDenied(map, s_providerA, {ExternalAuthValidation::UNAVAILABLE, "Subject", 0, 0},
         ExternalIdentityStatus::VALIDATION_FAILED);
   ExpectDenied(map, s_providerA, Validated(""), ExternalIdentityStatus::INVALID_SUBJECT);
   ExpectDenied(map, s_providerA, Validated(std::string("Subject\0different", 17)), ExternalIdentityStatus::INVALID_SUBJECT);
   ExpectDenied(map, s_providerA, Validated(std::string(1025, 'a')), ExternalIdentityStatus::INVALID_SUBJECT);

   const std::string maxSubject(1024, 'a');
   const ExternalIdentityMap longSubject({{s_providerA, true}}, {{s_providerA, maxSubject, s_accountA}});
   ExternalAuthAccount account{};
   AssertTrue(longSubject.resolve(s_providerA, Validated(maxSubject), account) == ExternalIdentityStatus::MAPPED);
   AssertTrue(account.userId == s_accountA.userId);

   // Opaque subjects are byte-exact, not locale-folded or Unicode-normalized.
   const ExternalIdentityMap bytes({{s_providerA, true}}, {{s_providerA, "\xC3\xA9", s_accountA}});
   AssertTrue(bytes.resolve(s_providerA, Validated("\xC3\xA9"), account) == ExternalIdentityStatus::MAPPED);
   ExpectDenied(bytes, s_providerA, Validated("e\xCC\x81"), ExternalIdentityStatus::UNMAPPED);
   EndTest();
}

static void TestInvalidConfiguration()
{
   StartTest(_T("External identity mapping: invalid snapshots fail closed"));

   const std::vector<ExternalAuthProvider> providers = {{s_providerA, true}};
   const ExternalIdentityBinding valid = {s_providerA, "Subject", s_accountA};

   auto check = [&](const ExternalIdentityMap& map)
   {
      AssertFalse(map.isValid());
      ExpectDenied(map, s_providerA, Validated("Subject"), ExternalIdentityStatus::INVALID_CONFIGURATION);
   };

   check(ExternalIdentityMap({{s_providerA, true}, {s_providerA, false}}, {valid}));
   check(ExternalIdentityMap({{s_providerA, true}, {{}, true}}, {valid}));
   check(ExternalIdentityMap(providers, {valid, valid}));
   check(ExternalIdentityMap(providers, {valid, {s_providerA, "Subject", s_accountB}}));
   check(ExternalIdentityMap(providers, {valid, {s_providerB, "Different", s_accountA}}));
   check(ExternalIdentityMap(providers, {valid, {s_providerA, "", s_accountB}}));
   check(ExternalIdentityMap(providers, {valid, {s_providerA, std::string("a\0b", 3), s_accountB}}));
   check(ExternalIdentityMap(providers, {valid, {s_providerA, std::string(1025, 'a'), s_accountB}}));
   check(ExternalIdentityMap(providers, {valid, {s_providerA, "Different", {0, s_accountB.userGuid}}}));
   check(ExternalIdentityMap(providers, {valid, {s_providerA, "Different", {s_accountB.userId, {}}}}));

   const ExternalIdentityMap empty({}, {});
   AssertTrue(empty.isValid());
   ExpectDenied(empty, s_providerA, Validated("Subject"), ExternalIdentityStatus::UNKNOWN_PROVIDER);
   EndTest();
}

static void TestNewSnapshot()
{
   StartTest(_T("External identity mapping: reload with removal and disablement"));

   const ExternalIdentityMap initial({{s_providerA, true}, {s_providerB, true}},
         {{s_providerA, "Subject", s_accountA}, {s_providerB, "Subject", s_accountB}});
   const ExternalIdentityMap removed({{s_providerA, true}, {s_providerB, true}},
         {{s_providerB, "Subject", s_accountB}});
   const ExternalIdentityMap disabled({{s_providerA, false}, {s_providerB, true}},
         {{s_providerA, "Subject", s_accountA}, {s_providerB, "Subject", s_accountB}});
   ExternalAuthAccount account{};
   AssertTrue(initial.resolve(s_providerA, Validated("Subject"), account) == ExternalIdentityStatus::MAPPED);
   ExpectDenied(removed, s_providerA, Validated("Subject"), ExternalIdentityStatus::UNMAPPED);
   ExpectDenied(disabled, s_providerA, Validated("Subject"), ExternalIdentityStatus::DISABLED_PROVIDER);
   AssertTrue(removed.resolve(s_providerB, Validated("Subject"), account) == ExternalIdentityStatus::MAPPED);
   AssertTrue(account.userId == s_accountB.userId);
   AssertTrue(disabled.resolve(s_providerB, Validated("Subject"), account) == ExternalIdentityStatus::MAPPED);
   AssertTrue(account.userId == s_accountB.userId);
   EndTest();
}

void TestExternalIdentityMapping()
{
   TestProviderScope();
   TestDenial();
   TestInvalidConfiguration();
   TestNewSnapshot();
}
