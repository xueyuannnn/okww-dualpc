#include "workflow_cpp_common.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace okww::rust::cpp_wf {
namespace {

using Op = WorkflowOp;

[[noreturn]] void failOp(const WorkflowRunner &r, Op op, double code) {
    r.action(op, {code});
    throw HostError{kHostError};
}

double minimum(double a, double b) { return b < a ? b : a; }
double maximum(double a, double b) { return a < b ? b : a; }

int intCast(double value) {
    const double t = std::trunc(value);
    if (std::isfinite(t) && t >= double((std::numeric_limits<int32_t>::min)()) &&
        t <= double((std::numeric_limits<int32_t>::max)())) {
        return int(t);
    }
    return (std::numeric_limits<int32_t>::min)();
}

void teamModeValid(const WorkflowRunner &r) {
    if (!r.flag(Op::TeamMutationModeImport) && !r.flag(Op::TeamMutationModeBuiltin)) {
        failOp(r, Op::TeamMutationFailure, 0.);
    }
}

double macroNumber(const WorkflowRunner &r, double index) {
    return r.scalar(Op::MacroNumber, {index});
}
bool macroFlag(const WorkflowRunner &r, double index) { return r.flag(Op::MacroFlag, {index}); }
void macroSetFlag(const WorkflowRunner &r, double index, bool value) {
    r.action(Op::SetMacroFlag, {index, value ? 1. : 0.});
}
void macroWait(const WorkflowRunner &r, double seconds) {
    r.action(Op::MacroPreciseWait, {maximum(0., seconds)});
}
void macroCleanup(const WorkflowRunner &r, bool previous) {
    macroSetFlag(r, 1., false);
    macroSetFlag(r, 4., previous);
    macroSetFlag(r, 5., false);
    r.action(Op::MacroReleaseNested);
}

void desktopNoticeCheckpoint(const WorkflowRunner &r) {
    if (r.flag(Op::NoticeDesktopHasCancellation) && r.flag(Op::NoticeDesktopCancelled)) {
        failOp(r, Op::NoticeDesktopFailure, 1.);
    }
}

} // namespace

bool runTeamsAndNotifications(const WorkflowRunner &r, WorkflowMethod method, const double *a,
                              size_t count, std::array<double, 3> &out) {
    (void)count;
    out = {0., 0., 0.};
    switch (method) {
    // TeamStoreCatalog
    case WorkflowMethod::TeamStoreCatalog: {
        r.action(Op::TeamCatalogScanDirectories);
        const int n = int(r.scalar(Op::TeamCatalogDirectoryCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::TeamCatalogSelectDirectory, {double(i)});
            if (!r.flag(Op::TeamCatalogConfigExists)) continue;
            try {
                r.action(Op::TeamCatalogReadConfig);
                r.action(Op::TeamCatalogReadMembers);
                r.action(Op::TeamCatalogComputeKey);
            } catch (const HostError &) {
                if (r.scalar(Op::ExceptionKind) != 6.) throw;
                r.action(Op::ClearException);
                r.action(Op::TeamCatalogRecordInvalid);
                continue;
            }
            r.action(Op::TeamCatalogClearLabels);
            const int members = int(r.scalar(Op::TeamCatalogMemberCount));
            for (int j = 0; j < members; ++j) r.action(Op::TeamCatalogAppendLabel, {double(j)});
            r.action(Op::TeamCatalogCreateItem);
            if (r.flag(Op::TeamCatalogIsPython)) {
                r.action(Op::TeamCatalogMarkPython);
                for (int j = 0; j < members; ++j) {
                    r.action(Op::TeamCatalogAppendPythonSource, {double(j)});
                }
                r.action(Op::TeamCatalogAssignPythonSources);
                r.action(Op::TeamCatalogFindPython);
                if (r.flag(Op::TeamCatalogPythonMissing)) {
                    r.action(Op::TeamCatalogSetAvailable, {0.});
                    r.action(Op::TeamCatalogPythonMissingError);
                } else {
                    r.action(Op::TeamCatalogSetAvailable, {1.});
                }
            } else if (r.flag(Op::TeamCatalogHasModule)) {
                r.action(Op::TeamCatalogAssignModuleSources);
                try {
                    r.action(Op::TeamCatalogVerifyModule);
                    r.action(Op::TeamCatalogSetAvailable, {1.});
                } catch (const HostError &) {
                    if (r.scalar(Op::ExceptionKind) == 7.) throw;
                    r.action(Op::ClearException);
                    r.action(Op::TeamCatalogSetAvailable, {0.});
                    r.action(Op::TeamCatalogSetVerificationError);
                }
            } else {
                r.action(Op::TeamCatalogSetAvailable, {0.});
                r.action(Op::TeamCatalogModuleMissingError);
            }
            r.action(Op::TeamCatalogAppendItem);
        }
        return true;
    }
    case WorkflowMethod::TeamStoreValidateEnabled: {
        r.action(Op::TeamCatalogLoadItems);
        r.action(Op::TeamCatalogCreateHash);
        const int n = int(r.scalar(Op::TeamCatalogItemCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::TeamCatalogSelectItem, {double(i)});
            if (r.flag(Op::TeamCatalogItemImportMode) && !r.flag(Op::TeamCatalogItemAvailable)) {
                failOp(r, Op::TeamCatalogFailure, 0.);
            }
            if (!r.flag(Op::TeamCatalogItemPython) || !r.flag(Op::TeamCatalogItemImportMode)) {
                continue;
            }
            r.action(Op::TeamCatalogAppendValidationTeam);
            r.action(Op::TeamCatalogComputeValidationDirectory);
            r.action(Op::TeamCatalogHashMemberKey);
            r.action(Op::TeamCatalogHashConfig);
            r.action(Op::TeamCatalogCreatePythonIterator);
            while (r.flag(Op::TeamCatalogPythonIteratorHasNext)) {
                r.action(Op::TeamCatalogAppendPythonPath);
            }
            r.action(Op::TeamCatalogSortPythonPaths);
            const int files = int(r.scalar(Op::TeamCatalogPythonPathCount));
            for (int j = 0; j < files; ++j) {
                r.action(Op::TeamCatalogSelectPythonPath, {double(j)});
                r.action(Op::TeamCatalogHashRelativePath);
                r.action(Op::TeamCatalogHashPythonBytes);
            }
            r.action(Op::TeamCatalogDropPythonIterator);
        }
        r.action(Op::TeamCatalogFinishFingerprint);
        r.action(Op::TeamCatalogLock);
        const bool unchanged = r.flag(Op::TeamCatalogFingerprintMatches);
        r.action(Op::TeamCatalogUnlock);
        if (unchanged) return true;
        if (r.scalar(Op::TeamCatalogValidationTeamCount) > 0.) r.action(Op::TeamCatalogValidatePython);
        r.action(Op::TeamCatalogLock);
        r.action(Op::TeamCatalogCommitFingerprint);
        r.action(Op::TeamCatalogUnlock);
        return true;
    }
    case WorkflowMethod::TeamStoreSelection: {
        r.action(Op::TeamCatalogLoadParty);
        const int n = int(r.scalar(Op::TeamCatalogPartyCount));
        for (int i = 0; i < n; ++i) {
            if (r.flag(Op::TeamCatalogPartyMemberPresent, {double(i)})) {
                r.action(Op::TeamCatalogAppendPartyMember, {double(i)});
            }
        }
        if (r.scalar(Op::TeamCatalogMemberCount) != 3. || r.flag(Op::TeamCatalogContainsBaseChar)) {
            return true;
        }
        r.action(Op::TeamCatalogLock);
        r.action(Op::TeamCatalogLoadSelectedConfig);
        if (!r.flag(Op::TeamCatalogConfigImportMode)) return true;
        r.action(Op::TeamCatalogComputeKey);
        if (r.flag(Op::TeamCatalogIsPython)) {
            r.action(Op::TeamCatalogReturnPythonKey);
            return true;
        }
        if (!r.flag(Op::TeamCatalogHasModule)) failOp(r, Op::TeamCatalogFailure, 1.);
        r.action(Op::TeamCatalogVerifyModule);
        r.action(Op::TeamCatalogReturnNativeKey);
        return true;
    }
    case WorkflowMethod::TeamStoreCreate:
        if (r.flag(Op::TeamCatalogSelectionEmpty)) return true;
        if (r.flag(Op::TeamCatalogSelectionPython)) {
            r.action(Op::TeamCatalogCreatePythonMacro);
            r.action(Op::TeamCatalogConfigureMacro);
            return true;
        }
        r.action(Op::TeamCatalogLock);
        if (!r.flag(Op::TeamCatalogHasModule)) failOp(r, Op::TeamCatalogFailure, 2.);
        r.action(Op::TeamCatalogCopyModule);
        r.action(Op::TeamCatalogUnlock);
        r.action(Op::TeamCatalogCreateNativeMacro);
        if (!r.flag(Op::TeamCatalogMacroPresent)) failOp(r, Op::TeamCatalogFailure, 3.);
        r.action(Op::TeamCatalogConfigureMacro);
        return true;

    // TeamEditor
    case WorkflowMethod::TeamEditorBuiltinText:
        r.action(Op::TeamEditorCreateResourceFile);
        if (!r.flag(Op::TeamEditorOpenResource)) failOp(r, Op::TeamEditorFailure, 0.);
        r.action(Op::TeamEditorReadResource);
        return true;
    case WorkflowMethod::TeamEditorDefinition: {
        if (a[0] < 0.) failOp(r, Op::TeamEditorFailure, 1.);
        r.action(Op::TeamEditorCreateTokenIterator);
        int depth = 0;
        bool opened = false;
        while (r.flag(Op::TeamEditorTokenHasNext)) {
            r.action(Op::TeamEditorSelectToken);
            if (r.flag(Op::TeamEditorTokenOpening)) {
                opened = true;
                depth += 1;
            } else if (r.flag(Op::TeamEditorTokenClosing) && opened) {
                depth -= 1;
                if (depth == 0) {
                    r.action(Op::TeamEditorDefinitionEnd);
                    if (r.flag(Op::TeamEditorEndBeforeText) && r.flag(Op::TeamEditorEndSemicolon)) {
                        r.action(Op::TeamEditorIncludeSemicolon);
                    }
                    r.action(Op::TeamEditorReturnDefinition);
                    return true;
                }
            }
        }
        failOp(r, Op::TeamEditorFailure, 2.);
    }
    case WorkflowMethod::TeamEditorBuiltin: {
        r.action(Op::TeamEditorCreateDeclaration);
        r.action(Op::TeamEditorListBuiltinFiles);
        const int n = int(r.scalar(Op::TeamEditorBuiltinFileCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::TeamEditorSelectBuiltinFile, {double(i)});
            if (r.flag(Op::TeamEditorDeclarationMatches)) {
                r.action(Op::TeamEditorChoosePrimary);
                break;
            }
        }
        const bool common = r.flag(Op::TeamEditorCommonCharacter);
        if (common) r.action(Op::TeamEditorChooseCommonPrimary);
        if (r.flag(Op::TeamEditorPrimaryEmpty)) failOp(r, Op::TeamEditorFailure, 3.);
        r.action(Op::TeamEditorInitialChoices);
        for (int i = 0; i < 2; ++i) {
            if (!r.flag(Op::TeamEditorCommonChoicePresent, {double(i)})) {
                r.action(Op::TeamEditorAppendCommonChoice, {double(i)});
            }
        }
        r.action(Op::TeamEditorLoadRustChoices);
        const int rc = int(r.scalar(Op::TeamEditorRustChoiceCount));
        for (int i = 0; i < rc; ++i) r.action(Op::TeamEditorAppendRustChoice, {double(i)});
        if (r.flag(Op::TeamEditorRequestedEmpty)) r.action(Op::TeamEditorUsePrimary);
        else r.action(Op::TeamEditorUseRequested);
        if (!r.flag(Op::TeamEditorSourceInChoices)) failOp(r, Op::TeamEditorFailure, 4.);
        if (r.flag(Op::TeamEditorSourceFull)) r.action(Op::TeamEditorStripFullPrefix);
        else r.action(Op::TeamEditorUseSourceFile);
        r.action(Op::TeamEditorLoadSelectedText);
        if (r.flag(Op::TeamEditorSourcePrimary)) r.action(Op::TeamEditorDeclarationOffset);
        if (common && r.flag(Op::TeamEditorSourcePrimary)) r.action(Op::TeamEditorCommonOffset);
        if (r.flag(Op::TeamEditorSourcePrimary)) {
            r.action(Op::TeamEditorWrapExcerpt);
            r.action(Op::TeamEditorResetOffset);
        }
        const int cn = int(r.scalar(Op::TeamEditorChoiceCount));
        for (int i = 0; i < cn; ++i) {
            r.action(Op::TeamEditorSelectChoice, {double(i)});
            if (r.flag(Op::TeamEditorChoiceFull)) r.action(Op::TeamEditorLabelFullChoice);
            else if (r.flag(Op::TeamEditorChoicePrimary)) r.action(Op::TeamEditorLabelPrimaryChoice);
            else r.action(Op::TeamEditorLabelPlainChoice);
            r.action(Op::TeamEditorAppendChoice);
        }
        const double focus =
            r.flag(Op::TeamEditorOffsetNegative) ? 1. : (r.scalar(Op::TeamEditorFocusLine) + 1.);
        r.action(Op::TeamEditorReturnBuiltin, {common ? 1. : 0., focus});
        return true;
    }
    case WorkflowMethod::TeamEditorPrimaryImported: {
        if (r.flag(Op::TeamEditorHsinCorePresent)) {
            r.action(Op::TeamEditorReturnHsinCore);
            return true;
        }
        r.action(Op::TeamEditorLoadSourceKeys);
        const int n = int(r.scalar(Op::TeamEditorSourceKeyCount));
        for (int i = 0; i < n; ++i) {
            if (r.flag(Op::TeamEditorSourceKeyCpp, {double(i)})) {
                r.action(Op::TeamEditorReturnSourceKey, {double(i)});
                return true;
            }
        }
        failOp(r, Op::TeamEditorFailure, 5.);
    }
    case WorkflowMethod::TeamStoreEditor: {
        r.action(Op::TeamEditorReadMembers);
        if (!r.flag(Op::TeamEditorMemberInTeam)) failOp(r, Op::TeamEditorFailure, 6.);
        r.action(Op::TeamEditorLoadTeamConfig);
        if (r.flag(Op::TeamEditorTeamConfigEmpty)) failOp(r, Op::TeamEditorFailure, 7.);
        if (!r.flag(Op::TeamEditorViewActive) && !r.flag(Op::TeamEditorViewImport)) {
            failOp(r, Op::TeamEditorFailure, 8.);
        }
        r.action(Op::TeamEditorReadMode);
        if (r.flag(Op::TeamEditorPythonTeam) &&
            (r.flag(Op::TeamEditorViewImport) || r.flag(Op::TeamEditorModeImport))) {
            r.action(Op::TeamEditorPythonSourceName);
            if (!r.flag(Op::TeamEditorRequestedEmpty) &&
                !r.flag(Op::TeamEditorRequestedMatchesPython)) {
                failOp(r, Op::TeamEditorFailure, 9.);
            }
            r.action(Op::TeamEditorCreatePythonFile);
            if (!r.flag(Op::TeamEditorOpenPythonFile) ||
                r.scalar(Op::TeamEditorPythonFileSize) > 8. * 1024. * 1024.) {
                failOp(r, Op::TeamEditorFailure, 10.);
            }
            r.action(Op::TeamEditorReadPythonCode);
            r.action(Op::TeamEditorDropPythonFile);
        } else if (r.flag(Op::TeamEditorViewImport) || r.flag(Op::TeamEditorModeImport)) {
            r.action(Op::TeamEditorTeamKey);
            if (!r.flag(Op::TeamEditorModulePresent)) failOp(r, Op::TeamEditorFailure, 11.);
            r.action(Op::TeamEditorLoadModuleSources);
            if (r.flag(Op::TeamEditorRequestedEmpty)) r.action(Op::TeamEditorUsePrimaryImported);
            else r.action(Op::TeamEditorUseRequested);
            r.action(Op::TeamEditorReadModuleCode);
            r.action(Op::TeamEditorComputePrimaryImported);
            r.action(Op::TeamEditorAppendPrimaryImportedChoice);
            r.action(Op::TeamEditorLoadSourceKeys);
            const int n = int(r.scalar(Op::TeamEditorSourceKeyCount));
            for (int i = 0; i < n; ++i) {
                if (!r.flag(Op::TeamEditorSourceKeyPrimary, {double(i)})) {
                    r.action(Op::TeamEditorAppendImportedChoice, {double(i)});
                }
            }
            r.action(Op::TeamEditorAssignImportedMetadata);
        } else {
            r.action(Op::TeamEditorReadBuiltinCode);
        }
        r.action(Op::TeamEditorAssignCharacter);
        r.action(Op::TeamEditorAssignActiveMode);
        const bool viewOnly = r.flag(Op::TeamEditorViewImport) && !r.flag(Op::TeamEditorModeImport);
        r.action(Op::TeamEditorAssignViewOnly, {viewOnly ? 1. : 0.});
        if (viewOnly) r.action(Op::TeamEditorSetReadOnly);
        return true;
    }

    // TeamModules
    case WorkflowMethod::TeamStoreLoadModule:
        r.action(Op::TeamModuleCreateLibrary);
        r.action(Op::TeamModuleSetLoadHints);
        if (!r.flag(Op::TeamModuleLoadLibrary)) failOp(r, Op::TeamModuleFailure, 0.);
        r.action(Op::TeamModuleResolveRuntimeAbi);
        if (!r.flag(Op::TeamModuleRuntimeAbiPresent) || r.scalar(Op::TeamModuleReadRuntimeAbi) != 2.) {
            failOp(r, Op::TeamModuleFailure, 1.);
        }
        r.action(Op::TeamModuleResolveManifest);
        r.action(Op::TeamModuleResolveFactory);
        if (!r.flag(Op::TeamModuleManifestReaderPresent) || !r.flag(Op::TeamModuleFactoryPresent)) {
            failOp(r, Op::TeamModuleFailure, 2.);
        }
        r.action(Op::TeamModuleReadManifestText);
        if (!r.flag(Op::TeamModuleManifestTextPresent)) failOp(r, Op::TeamModuleFailure, 3.);
        r.action(Op::TeamModuleParseManifest);
        if (!r.flag(Op::TeamModuleManifestObject)) failOp(r, Op::TeamModuleFailure, 4.);
        r.action(Op::TeamModuleAssignManifest);
        if (!r.flag(Op::TeamModuleFormatMatches) || r.scalar(Op::TeamModuleManifestAbi) != 1. ||
            r.scalar(Op::TeamModuleOriginalSourceCount) != 3.) {
            failOp(r, Op::TeamModuleFailure, 5.);
        }
        r.action(Op::TeamModuleValidateMembers);
        if (r.flag(Op::TeamModuleIdentifierEmpty)) failOp(r, Op::TeamModuleFailure, 6.);
        r.action(Op::TeamModuleReturnLoaded);
        return true;
    case WorkflowMethod::TeamStoreInitialize: {
        r.action(Op::TeamModuleInitialDirectories);
        if (r.flag(Op::TeamModuleSourceProjectExists)) r.action(Op::TeamModuleAppendBuildDirectory);
        r.action(Op::TeamModuleUniqueDirectories);
        const int n = int(r.scalar(Op::TeamModuleDirectoryCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::TeamModuleSelectDirectory, {double(i)});
            for (int j = 0; j < 5; ++j) {
                r.action(Op::TeamModuleBundledPath, {double(j)});
                if (!r.flag(Op::TeamModuleSelectedPathExists)) continue;
                r.action(Op::TeamModuleLoadSelected);
                r.action(Op::TeamModuleActivateBundled);
            }
        }
        r.action(Op::TeamModuleRegistryPath);
        if (r.flag(Op::TeamModuleRegistryExists)) {
            r.action(Op::TeamModuleReadRegistry);
            const int rn = int(r.scalar(Op::TeamModuleRegistryCount));
            for (int i = 0; i < rn; ++i) {
                r.action(Op::TeamModuleSelectRegistryEntry, {double(i)});
                if (!r.flag(Op::TeamModuleRegistryFilenameValid)) {
                    failOp(r, Op::TeamModuleFailure, 7.);
                }
                r.action(Op::TeamModuleRegisteredPath);
                if (!r.flag(Op::TeamModuleRegisteredDigestMatches)) {
                    failOp(r, Op::TeamModuleFailure, 8.);
                }
                r.action(Op::TeamModuleLoadSelected);
                if (!r.flag(Op::TeamModuleRegistryTeamMatches)) failOp(r, Op::TeamModuleFailure, 9.);
                r.action(Op::TeamModuleActivateRegistered);
            }
        }
        return true;
    }
    case WorkflowMethod::TeamStorePythonTeam: {
        const int n = int(r.scalar(Op::TeamModuleMemberCount));
        for (int i = 0; i < n; ++i) {
            if (!r.flag(Op::TeamModulePythonMemberExists, {double(i)})) return true;
        }
        out[0] = 1.;
        return true;
    }
    case WorkflowMethod::TeamStorePythonCommand:
        if (!r.flag(Op::TeamModuleFileSessionPresent)) r.action(Op::TeamModuleCreateFileSession);
        r.action(Op::TeamModuleRunPythonCommand);
        return true;
    case WorkflowMethod::TeamStoreVerifySources: {
        r.action(Op::TeamModuleLoadOriginalSources);
        const int n = int(r.scalar(Op::TeamModuleSourceCount));
        int present = 0;
        for (int i = 0; i < n; ++i) {
            r.action(Op::TeamModuleSelectOriginalSource, {double(i)});
            if (!r.flag(Op::TeamModuleOriginalSourceFilename)) {
                failOp(r, Op::TeamModuleFailure, 10.);
            }
            r.action(Op::TeamModuleOriginalSourcePath);
            if (r.flag(Op::TeamModuleSelectedPathExists)) {
                present += 1;
                if (!r.flag(Op::TeamModuleOriginalDigestMatches)) {
                    failOp(r, Op::TeamModuleFailure, 11.);
                }
            }
        }
        if (present == 3) return true;
        if (present != 0) failOp(r, Op::TeamModuleFailure, 12.);
        r.action(Op::TeamModuleReceiptPath);
        if (!r.flag(Op::TeamModuleReceiptExists)) failOp(r, Op::TeamModuleFailure, 13.);
        r.action(Op::TeamModuleReadReceipt);
        if (!r.flag(Op::TeamModuleReceiptIdMatches) ||
            !r.flag(Op::TeamModuleReceiptSourcesMatch)) {
            failOp(r, Op::TeamModuleFailure, 14.);
        }
        return true;
    }

    // TeamMutations
    case WorkflowMethod::TeamStoreSetMode:
        teamModeValid(r);
        r.action(Op::TeamMutationReadMembers);
        r.action(Op::TeamMutationLoadConfig);
        if (r.flag(Op::TeamMutationConfigEmpty)) failOp(r, Op::TeamMutationFailure, 1.);
        if (r.flag(Op::TeamMutationPythonTeam)) {
            r.action(Op::TeamMutationPythonMode);
            return true;
        }
        if (r.flag(Op::TeamMutationModeImport)) {
            if (!r.flag(Op::TeamMutationModuleForMembers)) failOp(r, Op::TeamMutationFailure, 2.);
            r.action(Op::TeamMutationVerifyMembers);
        }
        r.action(Op::TeamMutationAssignMode);
        r.action(Op::TeamMutationSaveConfig);
        return true;
    case WorkflowMethod::TeamStoreCreateTeam:
        r.action(Op::TeamMutationReadMembers);
        r.action(Op::TeamMutationLoadConfig);
        if (!r.flag(Op::TeamMutationConfigEmpty)) return true;
        r.action(Op::TeamMutationDefaultConfig);
        r.action(Op::TeamMutationSaveConfig);
        return true;
    case WorkflowMethod::TeamStoreSetAllModes: {
        teamModeValid(r);
        r.action(Op::TeamMutationReadCatalog);
        const int n = int(r.scalar(Op::TeamMutationCatalogCount));
        bool python = false;
        for (int i = 0; i < n; ++i) {
            python = python || r.flag(Op::TeamMutationCatalogItemPython, {double(i)});
        }
        if (python) r.action(Op::TeamMutationPythonAllModes);
        r.action(Op::TeamMutationReadCatalog);
        const int n2 = int(r.scalar(Op::TeamMutationCatalogCount));
        for (int i = 0; i < n2; ++i) {
            r.action(Op::TeamMutationSelectCatalogItem, {double(i)});
            r.action(Op::TeamMutationReadItemMembers);
            if (r.flag(Op::TeamMutationPythonTeam) || !r.flag(Op::TeamMutationModuleForMembers)) {
                continue;
            }
            if (r.flag(Op::TeamMutationModeImport)) r.action(Op::TeamMutationVerifyMembers);
            r.action(Op::TeamMutationAppendBeforeConfig);
        }
        const int bn = int(r.scalar(Op::TeamMutationBeforeCount));
        int changed = 0;
        try {
            for (int i = 0; i < bn; ++i) {
                r.action(Op::TeamMutationSelectBeforeConfig, {double(i)});
                r.action(Op::TeamMutationAssignMode);
                r.action(Op::TeamMutationSaveConfig);
                changed += 1;
            }
        } catch (const HostError &) {
            r.action(Op::ClearException);
            for (int i = 0; i < changed; ++i) {
                r.action(Op::TeamMutationRestoreBeforeConfig, {double(i)});
            }
            r.action(Op::RethrowHandled);
            throw;
        }
        return true;
    }
    case WorkflowMethod::TeamStoreRemoveTeam:
        r.action(Op::TeamMutationReadMembers);
        r.action(Op::TeamMutationLoadConfig);
        if (r.flag(Op::TeamMutationConfigEmpty)) failOp(r, Op::TeamMutationFailure, 1.);
        r.action(Op::TeamMutationRemovalSource);
        r.action(Op::TeamMutationRemovalDestination);
        if (!r.flag(Op::TeamMutationRemovalSourceWithinRoot) ||
            !r.flag(Op::TeamMutationRemovalDestinationWithinRoot)) {
            failOp(r, Op::TeamMutationFailure, 3.);
        }
        if (!r.flag(Op::TeamMutationCreateDeletedDirectory) ||
            !r.flag(Op::TeamMutationMoveToDeleted)) {
            failOp(r, Op::TeamMutationFailure, 4.);
        }
        r.action(Op::TeamMutationReturnRemovalDestination);
        return true;
    case WorkflowMethod::TeamStoreCode:
        r.action(Op::TeamMutationReadMembers);
        r.action(Op::TeamMutationComputeKey);
        if (!r.flag(Op::TeamMutationHasModule)) {
            r.action(Op::TeamMutationBuiltinCodeMessage);
            return true;
        }
        r.action(Op::TeamMutationReadModuleSources);
        if (!r.flag(Op::TeamMutationSourceExists) || !r.flag(Op::TeamMutationSourceSafe)) {
            failOp(r, Op::TeamMutationFailure, 5.);
        }
        r.action(Op::TeamMutationDraftPath);
        if (r.flag(Op::TeamMutationDraftExists)) r.action(Op::TeamMutationReadDraft);
        else r.action(Op::TeamMutationReadBundledSource);
        r.action(Op::TeamMutationReadDraftFlag);
        r.action(Op::TeamMutationReturnCode);
        return true;
    case WorkflowMethod::TeamStoreSaveDraft:
        r.action(Op::TeamMutationReadMembers);
        r.action(Op::TeamMutationComputeKey);
        if (r.flag(Op::TeamMutationPythonTeam) && r.flag(Op::TeamMutationPythonSourceSuffix)) {
            r.action(Op::TeamMutationReadPythonMember);
            if (!r.flag(Op::TeamMutationPythonMemberInTeam)) {
                failOp(r, Op::TeamMutationFailure, 6.);
            }
            r.action(Op::TeamMutationPythonSave);
            return true;
        }
        if (!r.flag(Op::TeamMutationHasModule) ||
            !r.flag(Op::TeamMutationModuleContainsSource) ||
            !r.flag(Op::TeamMutationSourceSafe)) {
            failOp(r, Op::TeamMutationFailure, 5.);
        }
        if (r.scalar(Op::TeamMutationUtf8Size) > 8. * 1024. * 1024.) {
            failOp(r, Op::TeamMutationFailure, 7.);
        }
        r.action(Op::TeamMutationSaveDraftBytes);
        return true;
    case WorkflowMethod::TeamStoreExportTeam:
        r.action(Op::TeamMutationReadMembers);
        r.action(Op::TeamMutationComputeKey);
        if (r.flag(Op::TeamMutationPythonTeam)) {
            r.action(Op::TeamMutationPythonExport);
            return true;
        }
        if (!r.flag(Op::TeamMutationHasModule)) failOp(r, Op::TeamMutationFailure, 8.);
        r.action(Op::TeamMutationCopyModule);
        r.action(Op::TeamMutationVerifyModule);
        r.action(Op::TeamMutationReadBinary);
        r.action(Op::TeamMutationWriteExportPackage);
        return true;
    case WorkflowMethod::TeamStoreImportTeam: {
        if (r.flag(Op::TeamMutationZipPath)) {
            r.action(Op::TeamMutationPythonImport);
            return true;
        }
        r.action(Op::TeamMutationReadPackageBytes);
        r.action(Op::TeamMutationParsePackage);
        if (!r.flag(Op::TeamMutationPackageFormat) ||
            r.scalar(Op::TeamMutationPackageAbi) != 1.) {
            failOp(r, Op::TeamMutationFailure, 9.);
        }
        r.action(Op::TeamMutationReadPackageManifest);
        r.action(Op::TeamMutationReadManifestMembers);
        r.action(Op::TeamMutationDecodeBinary);
        if (r.flag(Op::TeamMutationBinaryEmpty) ||
            r.scalar(Op::TeamMutationBinarySize) > 64. * 1024. * 1024. ||
            !r.flag(Op::TeamMutationBinaryDigestMatches)) {
            failOp(r, Op::TeamMutationFailure, 10.);
        }
        r.action(Op::TeamMutationTargetPath);
        if (!r.flag(Op::TeamMutationTargetExists)) r.action(Op::TeamMutationSaveBinary);
        else if (!r.flag(Op::TeamMutationTargetBytesMatch)) failOp(r, Op::TeamMutationFailure, 11.);
        r.action(Op::TeamMutationLoadTargetModule);
        if (!r.flag(Op::TeamMutationManifestMatches)) failOp(r, Op::TeamMutationFailure, 12.);
        r.action(Op::TeamMutationReceiptPath);
        r.action(Op::TeamMutationOriginalFiles);
        const int n = int(r.scalar(Op::TeamMutationOriginalFileCount));
        bool any = false;
        for (int i = 0; i < n; ++i) {
            any = any || r.flag(Op::TeamMutationOriginalFileExists, {double(i)});
        }
        if (any) r.action(Op::TeamMutationVerifyModule);
        r.action(Op::TeamMutationLoadConfig);
        if (r.flag(Op::TeamMutationConfigEmpty)) r.action(Op::TeamMutationMetadataConfig);
        r.action(Op::TeamMutationWriteReceipt);
        r.action(Op::TeamMutationRegistryPath);
        if (r.flag(Op::TeamMutationRegistryExists)) r.action(Op::TeamMutationReadRegistry);
        r.action(Op::TeamMutationRegisterTarget);
        r.action(Op::TeamMutationWriteRegistry);
        r.action(Op::TeamMutationActivateModule);
        r.action(Op::TeamMutationAssignImportMode);
        r.action(Op::TeamMutationSaveConfig);
        return true;
    }

    // TeamStore
    case WorkflowMethod::TeamStoreBytes:
        r.action(Op::TeamStoreCreateReadFile);
        if (!r.flag(Op::TeamStoreOpenReadFile) || r.scalar(Op::TeamStoreReadFileSize) > a[0]) {
            failOp(r, Op::TeamStoreFailure, 0.);
        }
        r.action(Op::TeamStoreReadAllBytes);
        return true;
    case WorkflowMethod::TeamStoreSaveBytes:
        if (!r.flag(Op::TeamStoreMakeFileDirectory)) failOp(r, Op::TeamStoreFailure, 1.);
        r.action(Op::TeamStoreCreateSaveFile);
        if (!r.flag(Op::TeamStoreOpenSaveFile) || !r.flag(Op::TeamStoreWriteAllBytes) ||
            !r.flag(Op::TeamStoreCommitBytes)) {
            failOp(r, Op::TeamStoreFailure, 2.);
        }
        return true;
    case WorkflowMethod::TeamStoreCanonical:
        r.action(Op::TeamStoreTrimName);
        if (r.flag(Op::TeamStoreShorekeeperAlias)) r.action(Op::TeamStoreCanonicalShorekeeper);
        if (r.flag(Op::TeamStoreLynaeAlias)) r.action(Op::TeamStoreCanonicalLinnai);
        return true;
    case WorkflowMethod::TeamStoreSafeSource:
        r.action(Op::TeamStoreSplitPath);
        out[0] = (!r.flag(Op::TeamStoreSourceEmpty) && !r.flag(Op::TeamStoreSourceAbsolute) &&
                  !r.flag(Op::TeamStoreSourceBackslash) && !r.flag(Op::TeamStoreSourceColon) &&
                  !r.flag(Op::TeamStoreSourceParent) && !r.flag(Op::TeamStoreSourceCurrent) &&
                  !r.flag(Op::TeamStoreSourceEmptyPart) && r.flag(Op::TeamStoreSourceExtension))
                     ? 1.
                     : 0.;
        return true;
    case WorkflowMethod::TeamStoreMembers: {
        const int kind = int(r.scalar(Op::TeamStoreMembersValueKind));
        if (kind == 0) {
            const int n = int(r.scalar(Op::TeamStoreMembersArrayCount));
            for (int i = 0; i < n; ++i) r.action(Op::TeamStoreAppendArrayMember, {double(i)});
        } else if (kind == 1) {
            r.action(Op::TeamStoreSplitMembers);
            const int n = int(r.scalar(Op::TeamStoreSplitMemberCount));
            for (int i = 0; i < n; ++i) r.action(Op::TeamStoreAppendStringMember, {double(i)});
        }
        r.action(Op::TeamStoreLoadClasses);
        const int n = int(r.scalar(Op::TeamStoreMemberCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::TeamStoreSelectMember, {double(i)});
            if (!r.flag(Op::TeamStoreClassSupported) || r.flag(Op::TeamStoreMemberBase) ||
                r.flag(Op::TeamStoreMemberDuplicate)) {
                failOp(r, Op::TeamStoreFailure, 3.);
            }
            r.action(Op::TeamStoreRememberMember);
        }
        if (n != 3) failOp(r, Op::TeamStoreFailure, 4.);
        r.action(Op::TeamStoreSortMembers);
        return true;
    }
    case WorkflowMethod::TeamStoreKey:
        r.action(Op::TeamStoreSortMembers);
        r.action(Op::TeamStoreJoinKey);
        return true;
    case WorkflowMethod::TeamStoreConfig:
        r.action(Op::TeamStoreComputeConfigPath);
        if (r.flag(Op::TeamStoreConfigExists)) r.action(Op::TeamStoreReadConfig);
        return true;
    case WorkflowMethod::TeamStoreSaveConfig:
        r.action(Op::TeamStoreAssignConfigTeam);
        if (!r.flag(Op::TeamStoreCreateConfigDirectory)) failOp(r, Op::TeamStoreFailure, 5.);
        r.action(Op::TeamStoreWriteConfig);
        return true;

    // TeamMacro
    case WorkflowMethod::MacroWait:
        macroWait(r, a[0]);
        return true;
    case WorkflowMethod::MacroRecord:
        if (int(a[0]) >= 0 && int(a[0]) <= 2) {
            r.action(Op::SetMacroSkillTime, {a[0], r.now()});
        }
        return true;
    case WorkflowMethod::MacroHold:
        r.action(Op::MacroMouseDown);
        macroSetFlag(r, 0., true);
        return true;
    case WorkflowMethod::MacroRelease:
        if (macroFlag(r, 0.)) {
            macroSetFlag(r, 0., false);
            r.action(Op::MacroMouseUp);
        }
        return true;
    case WorkflowMethod::MacroStart:
        r.action(Op::SetMacroStart, {r.now()});
        r.action(Op::ClearMacroMarks);
        return true;
    case WorkflowMethod::MacroMark:
        r.action(Op::AppendMacroMark, {r.now() - macroNumber(r, 13.)});
        return true;
    case WorkflowMethod::MacroNeed:
        if (a[0] == 0.) failOp(r, Op::MacroFailure, 0.);
        return true;
    case WorkflowMethod::MacroSpam: {
        const double interval = a[1] < 0. ? macroNumber(r, 0.) : a[1];
        if (!std::isfinite(a[0]) || a[0] < 0. || a[0] > 120. || interval < 0. || a[3] < 1.) {
            failOp(r, Op::MacroFailure, 1.);
        }
        const double value = a[0] / maximum(interval, 0.01);
        const int cap =
            (std::isfinite(value) ? int(value) : (std::numeric_limits<int32_t>::min)()) + 2;
        const int maxCount = a[2] < 0. ? cap : (std::min)(cap, int(a[2]));
        const double start = r.now();
        int n = 0;
        while (r.now() - start < a[0] && n < maxCount) {
            r.action(Op::MacroClick);
            n += 1;
            if (r.flag(Op::MacroHasSample) && n % int(a[3]) == 0) r.action(Op::MacroSample);
            const double remaining = a[0] - (r.now() - start);
            if (remaining <= 0.) break;
            macroWait(r, minimum(interval, remaining));
        }
        out[0] = double(n);
        return true;
    }
    case WorkflowMethod::MacroSpamKey: {
        double interval = r.scalar(Op::MacroSpamOption, {0.});
        const double clickInterval = r.scalar(Op::MacroSpamOption, {1.});
        const double pressesInit = r.scalar(Op::MacroSpamOption, {2.});
        if (!std::isfinite(a[0]) || a[0] < 0. || a[0] > 120. || interval < 0. ||
            clickInterval <= 0. || pressesInit > 12000.) {
            failOp(r, Op::MacroFailure, 2.);
        }
        const double start = r.now();
        if (pressesInit > 0.) interval = maximum(interval, a[0] / pressesInit);
        int n = 0;
        double nextClick = 0.;
        for (;;) {
            r.action(Op::MacroSender);
            n += 1;
            if (r.flag(Op::MacroHasStop) && r.flag(Op::MacroStop)) break;
            double left = a[0] - (r.now() - start);
            const double presses = r.scalar(Op::MacroSpamOption, {2.});
            if (presses >= 0.) {
                if (double(n) >= presses) break;
                left = interval;
            } else if (left <= 0.) {
                break;
            }
            if (n > 12000) failOp(r, Op::MacroFailure, 3.);
            const double end = r.now() + minimum(interval, left);
            while (r.now() < end) {
                const double now = r.now();
                if (r.flag(Op::MacroSpamPoke) && now >= nextClick) {
                    r.action(Op::MacroClick);
                    nextClick = now + r.scalar(Op::MacroSpamOption, {1.});
                }
                macroWait(r, minimum(0.02, end - r.now()));
            }
        }
        out[0] = double(n);
        return true;
    }
    case WorkflowMethod::MacroGap:
        if (a[0] <= 0.) return true;
        if (macroFlag(r, 1.)) out[0] = r.scalar(Op::MacroSpamNested, {a[0]});
        else macroWait(r, a[0]);
        return true;
    case WorkflowMethod::MacroTeammate: {
        r.action(Op::LoadMacroCharacters);
        const int n = int(r.scalar(Op::MacroCharacterCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::LoadMacroCharacter, {double(i)});
            if (r.flag(Op::MacroCharacterPresent) &&
                (r.flag(Op::MacroCharacterClassMatches) || r.flag(Op::MacroCharacterNameMatches))) {
                r.action(Op::ReturnMacroCharacter);
                break;
            }
        }
        return true;
    }
    case WorkflowMethod::MacroHandoff: {
        macroSetFlag(r, 6., false);
        r.action(Op::MacroSwitchSourceOut, {a[0]});
        r.action(Op::SetMacroTargetFlag, {0., 1.});
        r.action(Op::SetMacroTargetFlag, {1., a[0]});
        const bool intro = a[0] != 0. && r.scalar(Op::MacroSourceRole) == 1.;
        r.action(Op::SetMacroTargetFlag, {2., intro ? 1. : 0.});
        r.action(Op::SetMacroTargetSwitchIn, {r.now()});
        if (a[0] != 0.) {
            r.action(Op::MacroIntroFreeze);
            r.action(Op::SetMacroSourceOutro, {r.now()});
        }
        r.action(Op::SetCurrentMacroTarget);
        return true;
    }
    case WorkflowMethod::MacroQuickSwitch: {
        if (!r.flag(Op::MacroTargetPresent)) return true;
        if (r.flag(Op::MacroTargetCurrent)) {
            out[0] = 1.;
            return true;
        }
        if (!r.flag(Op::MacroCurrentPresent)) r.action(Op::FindMacroCurrent);
        if (!r.flag(Op::MacroCurrentPresent)) return true;
        r.action(Op::SaveMacroSwitchSource);
        r.action(Op::SetMacroSwitchPress, {r.now()});
        int i = 0;
        while (double(i) < r.scalar(Op::MacroSwitchOption, {0.})) {
            r.action(Op::MacroClick);
            if (double(i + 1) < r.scalar(Op::MacroSwitchOption, {0.})) {
                macroWait(r, r.scalar(Op::MacroSwitchOption, {1.}));
            }
            i += 1;
        }
        r.action(Op::MacroSwitchKey);
        const bool full = r.flag(Op::MacroAssumeConcerto) ||
                          (r.flag(Op::MacroReadConcerto) && r.flag(Op::MacroSourceConcerto));
        const double start = r.now();
        double last = start;
        double nextClick = 0.;
        int untrusted = 0;
        const double expected = r.scalar(Op::MacroLivePartySize);
        while (r.now() - start < r.scalar(Op::MacroSwitchOption, {2.})) {
            const double now = r.now();
            if (now - last >= macroNumber(r, 1.)) {
                r.action(Op::MacroSwitchKey);
                last = now;
            }
            if (r.flag(Op::MacroSwitchPoke) && now >= nextClick) {
                r.action(Op::MacroClick);
                nextClick = now + r.scalar(Op::MacroSwitchOption, {1.});
            }
            r.action(Op::MacroNextFrame);
            const bool visible = r.flag(Op::MacroInTeam);
            const bool hit = visible && r.flag(Op::MacroPartyTarget);
            const bool trusted = visible && r.scalar(Op::MacroPartyCount) >= expected;
            untrusted = (hit && !trusted) ? untrusted + 1 : 0;
            if (hit && (trusted || double(untrusted) >= macroNumber(r, 3.))) {
                r.action(Op::MacroHandoffNested, {full ? 1. : 0.});
                if (r.flag(Op::MacroSwitchClick)) r.action(Op::MacroClick);
                r.action(Op::MacroGapNested, {r.scalar(Op::MacroSwitchOption, {3.})});
                out[0] = 1.;
                return true;
            }
        }
        return true;
    }
    case WorkflowMethod::MacroOnField: {
        const double end = r.now() + a[0];
        r.action(Op::LoadMacroCharacters);
        for (;;) {
            r.action(Op::MacroNextFrame);
            if (r.flag(Op::MacroInTeam)) {
                const int n = int(r.scalar(Op::MacroCharacterCount));
                const int64_t visible = int64_t(int32_t(r.scalar(Op::MacroPartyCount)));
                if (visible >= int64_t(n)) {
                    for (int i = 0; i < n; ++i) {
                        r.action(Op::LoadMacroCharacter, {double(i)});
                        if (r.flag(Op::MacroCharacterPresent) && r.flag(Op::MacroCharacterOnField)) {
                            r.action(Op::ReturnMacroCharacter);
                            return true;
                        }
                    }
                }
            }
            if (r.now() >= end) break;
            macroWait(r, 0.03);
        }
        return true;
    }
    case WorkflowMethod::MacroWaitHud: {
        const double timeout = a[1] < 0. ? macroNumber(r, 4.) : a[1];
        const double start = r.now();
        bool gone = false;
        bool back = false;
        double nextClick = 0.;
        while (r.now() - start < timeout) {
            const double now = r.now();
            if (a[0] != 0. && now >= nextClick) {
                r.action(Op::MacroClick);
                nextClick = now + macroNumber(r, 0.);
            }
            r.action(Op::MacroNextFrame);
            if (!r.flag(Op::MacroInTeam)) gone = true;
            else if (gone || r.now() - start >= macroNumber(r, 5.)) {
                back = true;
                break;
            }
            macroWait(r, 0.01);
        }
        r.action(Op::MacroHudFreeze, {start});
        if (a[2] > 0.) {
            if (a[0] != 0.) r.action(Op::MacroSpamNested, {a[2]});
            else macroWait(r, a[2]);
        }
        out[0] = back ? 1. : 0.;
        return true;
    }
    case WorkflowMethod::MacroWaitHudUp: {
        const double start = r.now();
        while (r.now() - start < a[0]) {
            r.action(Op::MacroNextFrame);
            if (r.flag(Op::MacroInTeam)) {
                out[0] = 1.;
                return true;
            }
            macroWait(r, 0.02);
        }
        return true;
    }
    case WorkflowMethod::MacroConcertoAtLeast: {
        const double cap = a[1] < 0. ? macroNumber(r, 6.) : a[1];
        const double interval = a[2] < 0. ? macroNumber(r, 7.) : a[2];
        const double start = r.now();
        double nextClick = 0.;
        while (r.scalar(Op::MacroActorElapsed, {start}) < cap && r.now() - start < cap + 30.) {
            r.action(Op::MacroRefreshObservation);
            if (r.scalar(Op::MacroActorConcerto) >= a[0]) {
                out[0] = 1.;
                return true;
            }
            const double now = r.now();
            if (a[3] != 0. && now >= nextClick) {
                r.action(Op::MacroClick);
                nextClick = now + macroNumber(r, 0.);
            }
            macroWait(r, interval);
        }
        return true;
    }
    case WorkflowMethod::MacroPressUntilCd: {
        const double start = r.now();
        bool seen = false;
        int live = 0;
        double nextClick = 0.;
        while (r.now() - start < a[0]) {
            r.action(Op::MacroNextFrame);
            const bool hud = r.flag(Op::MacroInTeam);
            if (hud) {
                if (r.flag(Op::MacroAvailable)) seen = true;
                else if (seen && live > 0) {
                    out[0] = 1.;
                    return true;
                } else if (!seen && r.now() - start >= a[1]) {
                    return true;
                }
            }
            r.action(Op::MacroSender);
            if (hud) live += 1;
            const double end = r.now() + macroNumber(r, 8.);
            while (r.now() < end) {
                const double now = r.now();
                if (a[2] != 0. && now >= nextClick) {
                    r.action(Op::MacroClick);
                    nextClick = now + macroNumber(r, 0.);
                }
                macroWait(r, minimum(0.02, end - now));
            }
        }
        return true;
    }
    case WorkflowMethod::MacroPressResonance: {
        const double grace = a[1] < 0. ? macroNumber(r, 9.) : a[1];
        out[0] = r.scalar(Op::MacroPressSkillNested, {0., a[0], grace, a[2]});
        return true;
    }
    case WorkflowMethod::MacroPressEcho:
        out[0] = r.scalar(Op::MacroPressSkillNested, {1., a[0], a[1], 0.});
        return true;
    case WorkflowMethod::MacroEchoNow:
        r.action(Op::MacroEchoSpamNested, {a[0], a[1]});
        r.action(Op::MacroRecordEcho);
        return true;
    case WorkflowMethod::MacroOpenerPending:
        if (!macroFlag(r, 2.)) return true;
        if (macroNumber(r, 11.) > macroNumber(r, 10.)) {
            out[0] = (r.now() - macroNumber(r, 11.) >= macroNumber(r, 12.)) ? 1. : 0.;
            return true;
        }
        if (macroNumber(r, 10.) >= 0. && r.now() - macroNumber(r, 10.) < a[0]) return true;
        out[0] = macroFlag(r, 3.) ? 1. : 0.;
        return true;
    case WorkflowMethod::MacroExecute: {
        const bool previous = macroFlag(r, 4.);
        macroSetFlag(r, 4., true);
        macroSetFlag(r, 5., true);
        r.action(Op::SetMacroEntryCurrent);
        macroSetFlag(r, 1., false);
        r.action(Op::LoadMacroCharacters);
        const int n = int(r.scalar(Op::MacroCharacterCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::LoadMacroCharacter, {double(i)});
            if (r.flag(Op::MacroCharacterPresent)) r.action(Op::DisableMacroSwitchF);
        }
        r.action(Op::MacroStartNested);
        bool ok = false;
        try {
            r.action(Op::MacroBody);
            ok = true;
        } catch (const HostError &) {
            if (r.flag(Op::MacroErrorBroken)) {
                r.action(Op::ClearException);
                try {
                    r.action(Op::ReportMacroBroken);
                    ok = true;
                } catch (const HostError &) {
                }
            }
            if (!ok) {
                r.action(Op::ClearException);
                macroCleanup(r, previous);
                r.action(Op::RethrowHandled);
                throw HostError{kHostError};
            }
        }
        macroCleanup(r, previous);
        r.action(Op::ReportMacroMarks);
        out[0] = 1.;
        return true;
    }
    case WorkflowMethod::MacroReset:
        macroSetFlag(r, 2., true);
        return true;
    case WorkflowMethod::MacroCombatEnd:
        r.action(Op::MacroReleaseNested);
        macroSetFlag(r, 1., false);
        return true;

    // Notifications
    case WorkflowMethod::NoticeRequired:
        r.action(Op::NoticeTrimConfig);
        if (r.flag(Op::NoticeConfigEmpty)) failOp(r, Op::NoticeFailure, 0.);
        for (int i = 0; i < 3; ++i) {
            if (r.flag(Op::NoticeConfigControl, {double(i)})) failOp(r, Op::NoticeFailure, 1.);
        }
        return true;
    case WorkflowMethod::NoticeContent:
        if (r.flag(Op::NoticeTitleEmpty)) r.action(Op::NoticeReturnText);
        else r.action(Op::NoticeReturnTitleAndText);
        return true;
    case WorkflowMethod::NoticeChunks:
        while (!r.flag(Op::NoticeChunkTextEmpty)) {
            const double sz = r.scalar(Op::NoticeChunkTextSize);
            double cnt = (std::min)(a[0], sz);
            if (cnt < sz && r.flag(Op::NoticeChunkEndsHighSurrogate, {cnt})) cnt -= 1.;
            r.action(Op::NoticeAppendChunk, {cnt});
            r.action(Op::NoticeConsumeChunk, {cnt});
        }
        return true;
    case WorkflowMethod::NoticeWebhook:
        r.action(Op::NoticeParseWebhook);
        if (!r.flag(Op::NoticeWebhookValid) || !r.flag(Op::NoticeWebhookHttps) ||
            r.flag(Op::NoticeWebhookHostEmpty) || !r.flag(Op::NoticeWebhookUserEmpty)) {
            failOp(r, Op::NoticeFailure, 2.);
        }
        return true;
    case WorkflowMethod::NoticeMultipart: {
        r.action(Op::NoticeNewBoundary);
        r.action(Op::NoticeLoadFieldKeys);
        const int n = int(r.scalar(Op::NoticeFieldCount));
        for (int i = 0; i < n; ++i) r.action(Op::NoticeAppendFieldPart, {double(i)});
        const int fn = int(r.scalar(Op::NoticeFileCount));
        for (int i = 0; i < fn; ++i) r.action(Op::NoticeAppendFilePart, {double(i), double(i + 1)});
        r.action(Op::NoticeCloseMultipart);
        r.action(Op::NoticeReturnMultipart);
        return true;
    }
    case WorkflowMethod::NoticeWrappedBase64: {
        r.action(Op::NoticeEncodeBase64);
        const int n = int(r.scalar(Op::NoticeEncodedSize));
        for (int at = 0; at < n; at += 76) r.action(Op::NoticeAppendBase64Line, {double(at), 76.});
        return true;
    }
    case WorkflowMethod::NoticeAddress:
        if (!r.flag(Op::NoticeMailboxValid)) failOp(r, Op::NoticeFailure, 3.);
        return true;
    case WorkflowMethod::NoticeCheckpoint:
        if (r.flag(Op::NoticeHasCancellation) && r.flag(Op::NoticeCancelled)) {
            failOp(r, Op::NoticeFailure, 4.);
        }
        return true;
    case WorkflowMethod::NoticeRequests: {
        const int kind = int(r.scalar(Op::NoticeProviderKind));
        switch (kind) {
        case 0: {
            r.action(Op::NoticeDiscordWebhook);
            r.action(Op::NoticeContentChunks, {1900.});
            if (r.scalar(Op::NoticePartCount) == 0.) r.action(Op::NoticeAppendEmptyPart);
            const int n = int(r.scalar(Op::NoticePartCount));
            for (int i = 0; i < n; ++i) {
                r.action(Op::NoticeDiscordPayload, {double(i)});
                r.action(Op::NoticeClearFiles);
                if (i == 0) {
                    const int ic = int(r.scalar(Op::NoticeImageCount));
                    for (int j = 0; j < ic; ++j) r.action(Op::NoticeAppendDiscordImage, {double(j)});
                }
                r.action(Op::NoticeAppendDiscordRequest);
            }
            break;
        }
        case 1: {
            r.action(Op::NoticeTelegramToken);
            r.action(Op::NoticeTelegramChat);
            if (!r.flag(Op::NoticeTelegramTokenValid)) failOp(r, Op::NoticeFailure, 5.);
            r.action(Op::NoticeTelegramBase);
            r.action(Op::NoticeContentChunks, {4000.});
            const int n = int(r.scalar(Op::NoticePartCount));
            for (int i = 0; i < n; ++i) r.action(Op::NoticeAppendTelegramText, {double(i)});
            const int ic = int(r.scalar(Op::NoticeImageCount));
            for (int i = 0; i < ic; ++i) r.action(Op::NoticeAppendTelegramImage, {double(i)});
            break;
        }
        case 2: {
            r.action(Op::NoticeWecomWebhook);
            r.action(Op::NoticeContentChunks, {950.});
            const int n = int(r.scalar(Op::NoticePartCount));
            for (int i = 0; i < n; ++i) r.action(Op::NoticeAppendWecomText, {double(i)});
            const int ic = int(r.scalar(Op::NoticeImageCount));
            for (int i = 0; i < ic; ++i) {
                if (r.scalar(Op::NoticeImageSize, {double(i)}) > 2. * 1024. * 1024.) {
                    failOp(r, Op::NoticeFailure, 6.);
                }
                r.action(Op::NoticeAppendWecomImage, {double(i)});
            }
            break;
        }
        case 3: {
            for (int i = 0; i < 3; ++i) r.action(Op::NoticeQqRequired, {double(i)});
            if (!r.flag(Op::NoticeQqAppNumeric) || !r.flag(Op::NoticeQqChannelNumeric)) {
                failOp(r, Op::NoticeFailure, 7.);
            }
            r.action(Op::NoticeQqContent);
            if (r.scalar(Op::NoticeImageCount) > 0.) r.action(Op::NoticeQqImageSummary);
            r.action(Op::NoticeQqChunks, {1800.});
            const int n = int(r.scalar(Op::NoticePartCount));
            for (int i = 0; i < n; ++i) {
                r.action(Op::NoticeCreateQqRequest, {double(i)});
                r.action(Op::NoticeQqAuthorization);
                r.action(Op::NoticeAppendQqRequest);
            }
            break;
        }
        default:
            failOp(r, Op::NoticeFailure, 8.);
        }
        return true;
    }
    case WorkflowMethod::NoticeValidateResponse: {
        const int kind = int(r.scalar(Op::NoticeResponseProvider));
        if (kind == 0 || kind == 1) return true;
        r.action(Op::NoticeParseResponse);
        if (!r.flag(Op::NoticeResponseParseOk) || !r.flag(Op::NoticeResponseObject)) {
            failOp(r, Op::NoticeFailure, 9.);
        }
        r.action(Op::NoticeResponseFields);
        if (kind == 2 && !r.flag(Op::NoticeResponseOk)) failOp(r, Op::NoticeFailure, 10.);
        if (kind == 3 && (!r.flag(Op::NoticeResponseCodeNumber) || r.scalar(Op::NoticeResponseCode) != 0.)) {
            failOp(r, Op::NoticeFailure, 11.);
        }
        return true;
    }
    case WorkflowMethod::NoticeMime: {
        if (!r.flag(Op::NoticeBoundaryValid)) failOp(r, Op::NoticeFailure, 12.);
        r.action(Op::NoticeMimeSender);
        r.action(Op::NoticeMimeRecipient);
        r.action(Op::NoticeMimeHeader);
        if (r.flag(Op::NoticeTitleEmpty)) r.action(Op::NoticeDefaultSubject);
        else r.action(Op::NoticeUseSubject);
        r.action(Op::NoticeSubjectChunks, {12.});
        const int n = int(r.scalar(Op::NoticePartCount));
        for (int i = 0; i < n; ++i) r.action(Op::NoticeAppendSubjectWord, {double(i)});
        r.action(Op::NoticeMimeTypeHeader);
        r.action(Op::NoticeMimePlainPart);
        const int ic = int(r.scalar(Op::NoticeImageCount));
        for (int i = 0; i < ic; ++i) r.action(Op::NoticeMimeImagePart, {double(i), double(i + 1)});
        r.action(Op::NoticeMimeClosingBoundary);
        return true;
    }

    // NoticeTransport
    case WorkflowMethod::NoticeHttp: {
        r.action(Op::NoticeTransportCheckpoint);
        r.action(Op::NoticeHttpCreateManager);
        r.action(Op::NoticeHttpCreateRequest);
        r.action(Op::NoticeHttpContentType);
        r.action(Op::NoticeHttpRedirectPolicy);
        r.action(Op::NoticeHttpTransferTimeout, {30000.});
        r.action(Op::NoticeHttpHeaderKeys);
        const int n = int(r.scalar(Op::NoticeHttpHeaderCount));
        for (int i = 0; i < n; ++i) r.action(Op::NoticeHttpSetHeader, {double(i)});
        r.action(Op::NoticeHttpPost);
        r.action(Op::NoticeHttpCreateLoop);
        r.action(Op::NoticeHttpCreateTimer);
        r.action(Op::NoticeHttpTimerInterval, {50.});
        r.action(Op::NoticeHttpStartElapsed);
        r.action(Op::NoticeHttpBindPoll);
        r.action(Op::NoticeHttpBindFinished);
        r.action(Op::NoticeHttpStartTimer);
        if (!r.flag(Op::NoticeHttpFinished)) r.action(Op::NoticeHttpExecLoop);
        r.action(Op::NoticeTransportCheckpoint);
        const double status = r.scalar(Op::NoticeHttpStatus);
        if (r.scalar(Op::NoticeHttpError) != 0. || status < 200. || status >= 300. || std::isnan(status)) {
            r.action(Op::NoticeTransportFailure, {0., status});
            throw HostError{kHostError};
        }
        if (r.scalar(Op::NoticeHttpAvailable) > 1024. * 1024.) {
            r.action(Op::NoticeTransportFailure, {1., 0.});
            throw HostError{kHostError};
        }
        r.action(Op::NoticeHttpReadAll);
        return true;
    }
    case WorkflowMethod::NoticeHttpPoll:
        if ((r.flag(Op::NoticeTransportHasCancellation) && r.flag(Op::NoticeTransportCancelled)) ||
            r.scalar(Op::NoticeHttpElapsed) > 30000.) {
            r.action(Op::NoticeHttpAbort);
        }
        return true;
    case WorkflowMethod::NoticeSmtp: {
        r.action(Op::NoticeSmtpReadHost);
        r.action(Op::NoticeSmtpReadSender);
        r.action(Op::NoticeSmtpReadRecipient);
        const double port = r.scalar(Op::NoticeSmtpReadPort);
        if (port < 1. || port > 65535. || std::isnan(port)) {
            r.action(Op::NoticeTransportFailure, {2., 0.});
            throw HostError{kHostError};
        }
        r.action(Op::NoticeSmtpCreateSocket);
        r.action(Op::NoticeSmtpVerifyPeer);
        r.action(Op::NoticeSmtpTlsProtocol);
        const bool tls = r.flag(Op::NoticeSmtpUseTls);
        if (tls && port == 465.) r.action(Op::NoticeSmtpConnectEncrypted);
        else r.action(Op::NoticeSmtpConnectPlain);
        r.action(Op::NoticeSmtpUntilNested, {0.});
        if (tls && port == 465.) r.action(Op::NoticeSmtpUntilNested, {1.});
        r.action(Op::NoticeSmtpWelcome);
        r.action(Op::NoticeSmtpEhlo);
        if (tls && port != 465.) {
            r.action(Op::NoticeSmtpStartTlsCommand);
            r.action(Op::NoticeSmtpStartEncryption);
            r.action(Op::NoticeSmtpUntilNested, {1.});
            r.action(Op::NoticeSmtpEhlo);
        }
        r.action(Op::NoticeSmtpReadUser);
        if (!r.flag(Op::NoticeSmtpUserEmpty)) {
            r.action(Op::NoticeSmtpAuthLogin);
            r.action(Op::NoticeSmtpAuthUser);
            r.action(Op::NoticeSmtpAuthPassword);
        }
        r.action(Op::NoticeSmtpMailFrom);
        r.action(Op::NoticeSmtpRecipient);
        r.action(Op::NoticeSmtpData);
        r.action(Op::NoticeSmtpWriteMime);
        r.action(Op::NoticeSmtpAccepted);
        r.action(Op::NoticeSmtpWriteQuit);
        r.action(Op::NoticeSmtpWaitQuitWritten, {100.});
        r.action(Op::NoticeSmtpDisconnect);
        return true;
    }
    case WorkflowMethod::NoticeSmtpUntil:
        r.action(Op::NoticeSmtpStartElapsed);
        while (!r.flag(Op::NoticeSmtpWaitPredicate, {a[0]})) {
            r.action(Op::NoticeTransportCheckpoint);
            if (r.scalar(Op::NoticeSmtpElapsed) > 30000.) {
                r.action(Op::NoticeTransportFailure, {3., 0.});
                throw HostError{kHostError};
            }
            r.action(Op::NoticeSmtpWaitPoll, {a[0], 100.});
            if (r.flag(Op::NoticeSmtpDisconnected)) {
                r.action(Op::NoticeTransportFailure, {4., 0.});
                throw HostError{kHostError};
            }
        }
        return true;
    case WorkflowMethod::NoticeSmtpResponse: {
        int code = 0;
        int total = 0;
        for (;;) {
            r.action(Op::NoticeSmtpUntilNested, {2.});
            r.action(Op::NoticeSmtpReadLine, {8192.});
            const int sz = int(r.scalar(Op::NoticeSmtpLineSize));
            total += sz;
            if (sz < 4 || !r.flag(Op::NoticeSmtpLineEndsLf) || total > 65536) {
                r.action(Op::NoticeTransportFailure, {5., 0.});
                throw HostError{kHostError};
            }
            const auto next = r.call(Op::NoticeSmtpParseCode);
            if (next[1] == 0. || (code != 0 && next[0] != double(code))) {
                r.action(Op::NoticeTransportFailure, {6., 0.});
                throw HostError{kHostError};
            }
            code = int(next[0]);
            if (!r.flag(Op::NoticeSmtpLineContinues)) break;
        }
        bool expected = false;
        if (r.flag(Op::NoticeSmtpLineSpace)) {
            const int n = int(r.scalar(Op::NoticeSmtpExpectedCount));
            for (int i = 0; i < n; ++i) {
                if (r.scalar(Op::NoticeSmtpExpectedAt, {double(i)}) == double(code)) {
                    expected = true;
                    break;
                }
            }
        }
        if (!expected) {
            r.action(Op::NoticeTransportFailure, {7., double(code)});
            throw HostError{kHostError};
        }
        return true;
    }
    case WorkflowMethod::NoticeSmtpWrite:
        r.action(Op::NoticeTransportCheckpoint);
        if (r.scalar(Op::NoticeSmtpWritePayload) < 0.) {
            r.action(Op::NoticeTransportFailure, {8., 0.});
            throw HostError{kHostError};
        }
        r.action(Op::NoticeSmtpUntilNested, {3.});
        return true;
    case WorkflowMethod::NoticeSmtpCommand:
        r.action(Op::NoticeSmtpWriteCommand);
        r.action(Op::NoticeSmtpCommandResponse);
        return true;

    // NoticeQueue
    case WorkflowMethod::NoticeQueueSelectTransport:
        if (r.flag(Op::NoticeQueueHasOverride)) r.action(Op::NoticeQueueMoveOverride);
        else r.action(Op::NoticeQueueDefaultTransport);
        return true;
    case WorkflowMethod::NoticeQueueStop:
        r.action(Op::NoticeQueueSetStopping);
        r.action(Op::NoticeQueueNotifyAll);
        if (r.flag(Op::NoticeQueueJoinable)) r.action(Op::NoticeQueueJoin);
        return true;
    case WorkflowMethod::NoticeQueueIdle: {
        r.action(Op::NoticeQueueLock);
        const bool idle = r.flag(Op::NoticeQueueEmpty) && !r.flag(Op::NoticeQueueBusy);
        r.action(Op::NoticeQueueUnlock);
        out[0] = idle ? 1. : 0.;
        return true;
    }
    case WorkflowMethod::NoticeQueueSubmit: {
        r.action(Op::NoticeQueueFlags);
        bool enabled = false;
        for (int i = 0; i < 7; ++i) {
            if (r.flag(Op::NoticeQueueSubmittedFlag, {double(i)})) {
                enabled = true;
                break;
            }
        }
        if (!enabled) return true;
        r.action(Op::NoticeQueueLock);
        if (!r.flag(Op::NoticeQueueStopping)) {
            if (r.scalar(Op::NoticeQueueSize) >= 32.) {
                if (r.flag(Op::NoticeQueueHasReporter)) r.action(Op::NoticeQueueReportFull);
            } else {
                r.action(Op::NoticeQueuePush);
                r.action(Op::NoticeQueueNotifyOne);
            }
        }
        r.action(Op::NoticeQueueUnlock);
        return true;
    }
    case WorkflowMethod::NoticeQueueRun:
        r.action(Op::NoticeQueueCancellation);
        while (!r.flag(Op::NoticeQueueStopping)) {
            r.action(Op::NoticeQueueNewItem);
            r.action(Op::NoticeQueueLock);
            r.action(Op::NoticeQueueWaitReady);
            if (r.flag(Op::NoticeQueueStopping)) {
                r.action(Op::NoticeQueueUnlock);
                r.action(Op::NoticeQueueDropItem);
                break;
            }
            r.action(Op::NoticeQueueTakeFront);
            r.action(Op::NoticeQueuePopFront);
            r.action(Op::NoticeQueueSetBusy, {1.});
            r.action(Op::NoticeQueueUnlock);
            r.action(Op::NoticeQueueChannels);
            for (int i = 0; i < 7; ++i) {
                if (r.flag(Op::NoticeQueueStopping)) break;
                if (!r.flag(Op::NoticeQueueItemFlag, {double(i)})) continue;
                try {
                    if (i == 4) {
                        r.action(Op::NoticeQueueSmtp);
                    } else if (i == 5 || i == 6) {
                        r.action(Op::NoticeQueueDesktop, {double(i)});
                    } else {
                        r.action(Op::NoticeQueueRequests, {double(i)});
                        const int n = int(r.scalar(Op::NoticeQueueRequestCount));
                        for (int j = 0; j < n; ++j) {
                            r.action(Op::NoticeQueueSend, {double(j)});
                            r.action(Op::NoticeQueueValidate, {double(i)});
                        }
                        r.action(Op::NoticeQueueClearRequests);
                    }
                    if (r.flag(Op::NoticeQueueHasReporter)) {
                        r.action(Op::NoticeQueueReportSuccess, {double(i)});
                    }
                } catch (const HostError &) {
                    if (r.scalar(Op::ExceptionKind) == 7.) throw;
                    r.action(Op::ClearException);
                    r.action(Op::NoticeQueueClearRequests);
                    if (!r.flag(Op::NoticeQueueStopping) && r.flag(Op::NoticeQueueHasReporter)) {
                        r.action(Op::NoticeQueueReportError, {double(i)});
                    }
                    r.action(Op::ClearException);
                }
            }
            r.action(Op::NoticeQueueSetBusy, {0.});
            r.action(Op::NoticeQueueLock);
            r.action(Op::NoticeQueueDelay, {5.});
            r.action(Op::NoticeQueueUnlock);
            r.action(Op::NoticeQueueDropChannels);
            r.action(Op::NoticeQueueDropItem);
        }
        r.action(Op::NoticeQueueSetBusy, {0.});
        return true;
    case WorkflowMethod::NoticeQueueReadyPredicate:
        out[0] = (r.flag(Op::NoticeQueueStopping) || !r.flag(Op::NoticeQueueEmpty)) ? 1. : 0.;
        return true;
    case WorkflowMethod::NoticeQueueDelayPredicate:
        out = r.call(Op::NoticeQueueStopping);
        return true;

    // NoticeDesktop
    case WorkflowMethod::NoticeDesktopBoundedCapture:
        if (!r.flag(Op::NoticeDesktopHasCapture) || a[0] < 1. || a[0] > 30000.) {
            failOp(r, Op::NoticeDesktopFailure, 0.);
        }
        desktopNoticeCheckpoint(r);
        if (r.flag(Op::NoticeDesktopClaimCapture)) failOp(r, Op::NoticeDesktopFailure, 2.);
        r.action(Op::NoticeDesktopCreatePromise);
        r.action(Op::NoticeDesktopGetFuture);
        try {
            r.action(Op::NoticeDesktopSpawnCapture);
        } catch (const HostError &) {
            r.action(Op::ClearException);
            r.action(Op::NoticeDesktopReleaseCapture);
            r.action(Op::RethrowHandled);
            throw;
        }
        r.action(Op::NoticeDesktopTimerStart);
        for (;;) {
            desktopNoticeCheckpoint(r);
            if (r.flag(Op::NoticeDesktopFutureReady, {20.})) {
                r.action(Op::NoticeDesktopFutureGet);
                break;
            }
            if (r.scalar(Op::NoticeDesktopTimerElapsed) >= a[0]) {
                failOp(r, Op::NoticeDesktopFailure, 3.);
            }
        }
        return true;
    case WorkflowMethod::NoticeDesktopCaptureWorker:
        try {
            r.action(Op::NoticeDesktopExecuteCapture);
        } catch (const HostError &) {
            r.action(Op::NoticeDesktopRememberException);
            r.action(Op::ClearException);
        }
        r.action(Op::NoticeDesktopReleaseCapture);
        if (r.flag(Op::NoticeDesktopCaptureFailed)) r.action(Op::NoticeDesktopPromiseException);
        else r.action(Op::NoticeDesktopPromiseValue);
        return true;
    case WorkflowMethod::NoticeDesktopContact: {
        r.action(Op::NoticeDesktopFoldNickname);
        if (r.flag(Op::NoticeDesktopNicknameEmpty)) return true;
        r.action(Op::NoticeDesktopContactHeadings);
        if (a[0] == 0.) {
            r.action(Op::NoticeDesktopContactSection,
                     {0., double((std::numeric_limits<int32_t>::max)())});
        } else {
            const int n = int(r.scalar(Op::NoticeDesktopLineCount));
            for (int i = 0; i < n; ++i) {
                if (r.flag(Op::NoticeDesktopAllowedHeading, {double(i)})) {
                    const double start = r.scalar(Op::NoticeDesktopLineBottom, {double(i)});
                    double end = double((std::numeric_limits<int32_t>::max)());
                    for (int j = 0; j < n; ++j) {
                        if (r.flag(Op::NoticeDesktopAnyHeading, {double(j)})) {
                            const double y = r.scalar(Op::NoticeDesktopLineY, {double(j)});
                            if (y >= start) end = (std::min)(end, y);
                        }
                    }
                    r.action(Op::NoticeDesktopContactSection, {start, end});
                }
            }
        }
        const int sections = int(r.scalar(Op::NoticeDesktopSectionCount));
        for (int s = 0; s < sections; ++s) {
            const auto section = r.call(Op::NoticeDesktopSectionAt, {double(s)});
            const int n = int(r.scalar(Op::NoticeDesktopLineCount));
            for (int i = 0; i < n; ++i) {
                r.action(Op::NoticeDesktopLineCenter, {double(i)});
                if (r.flag(Op::NoticeDesktopNicknameMatches, {double(i)})) {
                    const double y = r.scalar(Op::NoticeDesktopCenterY);
                    if (y >= section[0] && y < section[1]) {
                        if (r.flag(Op::NoticeDesktopContactFound) &&
                            !r.flag(Op::NoticeDesktopSameContactPoint)) {
                            r.action(Op::NoticeDesktopClearContact);
                            return true;
                        }
                        r.action(Op::NoticeDesktopUseContactPoint);
                    }
                }
            }
        }
        return true;
    }

    // NoticeMessenger
    case WorkflowMethod::NoticeMessengerCheck:
        if (r.flag(Op::NoticeMessengerHasCancellation) && r.flag(Op::NoticeMessengerCancelled)) {
            failOp(r, Op::NoticeMessengerFailure, 0.);
        }
        if (!r.flag(Op::NoticeMessengerWindowExists)) failOp(r, Op::NoticeMessengerFailure, 1.);
        return true;
    case WorkflowMethod::NoticeMessengerWait:
        r.action(Op::NoticeMessengerStartTimer);
        while (r.scalar(Op::NoticeMessengerElapsed) < a[0] * 1000.) {
            r.action(Op::NoticeMessengerCheck);
            r.action(Op::NoticeMessengerSleep, {50.});
        }
        return true;
    case WorkflowMethod::NoticeMessengerBackground:
        r.action(Op::NoticeMessengerStartTimer);
        while (r.flag(Op::NoticeMessengerForegroundRoot) ||
               r.flag(Op::NoticeMessengerForegroundProcess)) {
            r.action(Op::NoticeMessengerCheck);
            if (r.scalar(Op::NoticeMessengerElapsed) > 120000.) {
                failOp(r, Op::NoticeMessengerFailure, 2.);
            }
            r.action(Op::NoticeMessengerWait, {0.25});
        }
        r.action(Op::NoticeMessengerCheck);
        return true;
    case WorkflowMethod::NoticeMessengerMessage:
        r.action(Op::NoticeMessengerBackground);
        if (!r.flag(Op::NoticeMessengerSendMessage, {1000.})) {
            failOp(r, Op::NoticeMessengerFailure, 3.);
        }
        return true;
    case WorkflowMethod::NoticeMessengerKey: {
        uint32_t flags = uint32_t(r.scalar(Op::NoticeMessengerKeyScanFlags));
        if (a[0] == 0.) flags |= (1u << 30) | (1u << 31);
        r.action(Op::NoticeMessengerKeyFlags, {double(flags)});
        r.action(a[0] != 0. ? Op::NoticeMessengerKeyDown : Op::NoticeMessengerKeyUp);
        return true;
    }
    case WorkflowMethod::NoticeMessengerTap:
        r.action(Op::NoticeMessengerKey, {1.});
        r.action(Op::NoticeMessengerKey, {0.});
        return true;
    case WorkflowMethod::NoticeMessengerClick:
        r.action(a[1] != 0. ? Op::NoticeMessengerRenderTarget : Op::NoticeMessengerOriginalTarget);
        if (!r.flag(Op::NoticeMessengerTargetIsOriginal)) r.action(Op::NoticeMessengerMapPoint);
        r.action(Op::NoticeMessengerPointParameter);
        r.action(Op::NoticeMessengerMouseMove);
        r.action(Op::NoticeMessengerMouseDown, {a[0]});
        r.action(Op::NoticeMessengerMouseUp, {a[0]});
        return true;
    case WorkflowMethod::NoticeMessengerType: {
        const int n = int(r.scalar(Op::NoticeMessengerTextSize));
        for (int i = 0; i < n; ++i) r.action(Op::NoticeMessengerCharacter, {double(i)});
        return true;
    }
    case WorkflowMethod::NoticeMessengerRead:
        r.action(Op::NoticeMessengerBackground);
        r.action(Op::NoticeMessengerCapture);
        r.action(Op::NoticeMessengerCheck);
        r.action(Op::NoticeMessengerOcr);
        r.action(Op::NoticeMessengerCheck);
        return true;
    case WorkflowMethod::NoticeMessengerFind: {
        const int n = int(r.scalar(Op::NoticeMessengerNameCount));
        for (int i = 0; i < n; ++i) r.action(Op::NoticeMessengerFoldName, {double(i)});
        r.action(Op::NoticeMessengerStartTimer);
        for (;;) {
            r.action(Op::NoticeMessengerRead);
            const int lines = int(r.scalar(Op::NoticeMessengerLineCount));
            for (int line = 0; line < lines; ++line) {
                r.action(Op::NoticeMessengerFoldLine, {double(line)});
                for (int i = 0; i < n; ++i) {
                    const Op op = a[2] != 0. ? Op::NoticeMessengerTextSuffix
                                             : (a[1] != 0. ? Op::NoticeMessengerTextEqual
                                                           : Op::NoticeMessengerTextContains);
                    if (r.flag(op, {double(i)})) {
                        r.action(Op::NoticeMessengerFoundLine, {double(line)});
                        return true;
                    }
                }
            }
            r.action(Op::NoticeMessengerDropLines);
            r.action(Op::NoticeMessengerWait, {0.15});
            if (!(r.scalar(Op::NoticeMessengerElapsed) < a[0] * 1000.)) break;
        }
        return true;
    }
    case WorkflowMethod::NoticeMessengerConfirmRecipient:
        if (!r.flag(Op::NoticeMessengerFindRecipient, {2.})) {
            failOp(r, Op::NoticeMessengerFailure, 4.);
        }
        return true;
    case WorkflowMethod::NoticeMessengerClear:
        if (a[0] != 0.) {
            r.action(Op::NoticeMessengerControlDown);
            try {
                r.action(Op::NoticeMessengerTapA);
            } catch (const HostError &) {
                try {
                    r.action(Op::NoticeMessengerControlUp);
                } catch (const HostError &) {
                }
                throw;
            }
            r.action(Op::NoticeMessengerControlUp);
            r.action(Op::NoticeMessengerTapBackspace);
            r.action(Op::NoticeMessengerTapDelete);
        } else {
            r.action(Op::NoticeMessengerTapEnd);
            for (int i = 0; i < 256; ++i) r.action(Op::NoticeMessengerTapBackspace);
            r.action(Op::NoticeMessengerTapHome);
            for (int i = 0; i < 256; ++i) r.action(Op::NoticeMessengerTapDelete);
        }
        return true;

    // NoticeDelivery
    case WorkflowMethod::NoticeDeliveryImage:
        r.action(Op::NoticeDeliveryConfirm);
        r.action(Op::NoticeDeliveryClipboard);
        r.action(Op::NoticeDeliveryComposerSurface, {0.});
        r.action(Op::NoticeDeliveryWait, {1.});
        r.action(Op::NoticeDeliveryComposerSurface, {1.});
        r.action(Op::NoticeDeliveryWait, {1.});
        r.action(Op::NoticeDeliveryTimerStart);
        for (;;) {
            r.action(Op::NoticeDeliveryPopupCandidates, {0.});
            r.action(Op::NoticeDeliveryRenderSurface);
            if (!r.flag(Op::NoticeDeliveryRenderIsRoot)) r.action(Op::NoticeDeliveryPrependRender);
            r.action(Op::NoticeDeliveryAppendRoot);
            const int n = int(r.scalar(Op::NoticeDeliveryCandidateCount));
            for (int i = 0; i < n; ++i) {
                r.action(Op::NoticeDeliveryCandidate, {double(i)});
                if (r.flag(Op::NoticeDeliveryFindPaste)) {
                    r.action(Op::NoticeDeliveryUseMenu);
                    break;
                }
            }
            if (r.flag(Op::NoticeDeliveryHasPaste)) {
                r.action(Op::NoticeDeliveryDropCandidates);
                break;
            }
            r.action(Op::NoticeDeliveryWait, {0.15});
            r.action(Op::NoticeDeliveryDropCandidates);
            if (r.scalar(Op::NoticeDeliveryElapsed) >= 8000.) break;
        }
        if (!r.flag(Op::NoticeDeliveryHasPaste)) failOp(r, Op::NoticeDeliveryFailure, 0.);
        r.action(Op::NoticeDeliveryClickPaste);
        r.action(Op::NoticeDeliveryWait, {1.});
        r.action(Op::NoticeDeliveryConfirm);
        r.action(Op::NoticeDeliveryClickSend);
        r.action(Op::NoticeDeliveryWait, {1.});
        return true;
    case WorkflowMethod::NoticeDeliveryInitialize: {
        const auto sz = r.call(Op::NoticeDeliveryClientSize);
        r.action(Op::NoticeDeliveryQueryDpi);
        double dpi = r.scalar(Op::NoticeDeliveryDpi);
        if (dpi <= 0.) {
            dpi = 1.;
            r.action(Op::NoticeDeliverySetDpi, {dpi});
        }
        const int panel = intCast((a[0] != 0. ? 295. : 377.) * dpi);
        const int left = intCast(55. * dpi);
        const int height = intCast(120. * dpi);
        const int top = intCast(75. * dpi);
        const int w = int(sz[0]);
        const int h = int(sz[1]);
        r.action(Op::NoticeDeliverySetSearchRect,
                 {double(left), 0., double((std::max)(1, panel - left)), double(height)});
        r.action(Op::NoticeDeliverySetContactsRect,
                 {double(left), double(top), double((std::max)(1, panel - left)),
                  double((std::max)(1, h - top))});
        r.action(Op::NoticeDeliverySetHeaderRect,
                 {double(panel), 0., double((std::max)(1, w - panel)), double(height)});
        const int sendLeft = (std::max)(panel, w - intCast(260. * dpi));
        r.action(Op::NoticeDeliverySetSendRect,
                 {double(sendLeft), double((std::max)(0, h - intCast(150. * dpi))),
                  double((std::max)(1, w - sendLeft)), double(intCast(150. * dpi))});
        return true;
    }
    case WorkflowMethod::NoticeDeliverySend: {
        r.action(Op::NoticeDeliveryBackground);
        r.action(Op::NoticeDeliveryWait, {5.});
        if (r.flag(Op::NoticeDeliveryInitialContact)) {
            r.action(Op::NoticeDeliveryClickInitialContact);
        } else if (!(r.flag(Op::NoticeDeliveryFindReadySend, {0.6}) &&
                     r.flag(Op::NoticeDeliveryFindReadyHeader, {0.6}))) {
            r.action(Op::NoticeDeliveryFindSearch, {1.5});
            r.action(Op::NoticeDeliveryClickSearch);
            r.action(Op::NoticeDeliveryWait, {1.});
            r.action(Op::NoticeDeliveryClear, {1.});
            r.action(Op::NoticeDeliveryWait, {1.});
            r.action(r.flag(Op::NoticeDeliveryIsWechat) ? Op::NoticeDeliveryTypeWechatNickname
                                                        : Op::NoticeDeliveryTypeFullNickname);
            r.action(Op::NoticeDeliveryWait, {1.});
            r.action(Op::NoticeDeliveryTimerStart);
            for (;;) {
                r.action(Op::NoticeDeliveryPopupCandidates, {1.});
                r.action(Op::NoticeDeliveryAppendRoot);
                const int n = int(r.scalar(Op::NoticeDeliveryCandidateCount));
                for (int i = 0; i < n; ++i) {
                    r.action(Op::NoticeDeliveryCandidate, {double(i)});
                    const bool root = r.flag(Op::NoticeDeliveryCandidateIsRoot);
                    if (r.flag(Op::NoticeDeliveryFindContact, {root ? 1. : 0.})) {
                        r.action(Op::NoticeDeliveryUseSelected);
                        break;
                    }
                }
                if (r.flag(Op::NoticeDeliveryHasSelected)) {
                    r.action(Op::NoticeDeliveryDropCandidates);
                    break;
                }
                r.action(Op::NoticeDeliveryWait, {0.3});
                r.action(Op::NoticeDeliveryDropCandidates);
                if (r.scalar(Op::NoticeDeliveryElapsed) >= 8000.) break;
            }
            if (!r.flag(Op::NoticeDeliveryHasSelected)) failOp(r, Op::NoticeDeliveryFailure, 1.);
            r.action(Op::NoticeDeliveryClickSelected);
            r.action(Op::NoticeDeliveryWait, {1.});
            if (!r.flag(Op::NoticeDeliveryIsWechat) && !r.flag(Op::NoticeDeliverySelectedIsRoot) &&
                r.flag(Op::NoticeDeliverySelectedVisible)) {
                r.action(Op::NoticeDeliveryEscape);
            }
        }
        if (!r.flag(Op::NoticeDeliveryFindSend, {8.})) failOp(r, Op::NoticeDeliveryFailure, 2.);
        r.action(Op::NoticeDeliveryConfirm);
        const auto pt = r.call(Op::NoticeDeliverySendPoint);
        r.action(Op::NoticeDeliverySetComposer,
                 {double((std::max)(20, int(pt[0]) - 80)),
                  double((std::max)(20, int(pt[1]) - 45))});
        r.action(Op::NoticeDeliveryClickComposer);
        r.action(Op::NoticeDeliveryWait, {1.});
        r.action(Op::NoticeDeliveryClear, {0.});
        r.action(Op::NoticeDeliveryWait, {1.});
        r.action(r.flag(Op::NoticeDeliveryTitleEmpty) ? Op::NoticeDeliveryBodyText
                                                      : Op::NoticeDeliveryTitleText);
        r.action(Op::NoticeDeliveryTypeText);
        r.action(Op::NoticeDeliveryWait, {1.});
        r.action(Op::NoticeDeliveryConfirm);
        r.action(Op::NoticeDeliveryClickSend);
        r.action(Op::NoticeDeliveryWait, {1.});
        const int n = int(r.scalar(Op::NoticeDeliveryImageCount));
        for (int i = 0; i < n; ++i) r.action(Op::NoticeDeliverySendImage, {double(i)});
        return true;
    }
    case WorkflowMethod::NoticeDeliveryEntry:
        r.action(a[0] != 0. ? Op::NoticeDeliveryReadWechatNickname : Op::NoticeDeliveryReadQqNickname);
        if (r.flag(Op::NoticeDeliveryNicknameEmpty)) failOp(r, Op::NoticeDeliveryFailure, 3.);
        r.action(Op::NoticeDeliveryConstructAndSend);
        return true;

    // NoticeClipboard
    case WorkflowMethod::NoticeClipboardCreate: {
        if (!r.flag(Op::NoticeClipboardCreateOwner)) failOp(r, Op::NoticeClipboardFailure, 0.);
        r.action(Op::NoticeClipboardDecode);
        if (r.flag(Op::NoticeClipboardImageEmpty)) {
            r.action(Op::NoticeClipboardDestroyOwner);
            failOp(r, Op::NoticeClipboardFailure, 1.);
        }
        const int cols = int(r.scalar(Op::NoticeClipboardImageCols));
        const int stride = (cols * 3 + 3) & ~3;
        r.action(Op::NoticeClipboardStride, {double(stride)});
        if (!r.flag(Op::NoticeClipboardAllocateImage)) {
            r.action(Op::NoticeClipboardDestroyOwner);
            failOp(r, Op::NoticeClipboardFailure, 2.);
        }
        if (!r.flag(Op::NoticeClipboardLockImage)) {
            r.action(Op::NoticeClipboardFreeMemory);
            r.action(Op::NoticeClipboardDestroyOwner);
            failOp(r, Op::NoticeClipboardFailure, 3.);
        }
        r.action(Op::NoticeClipboardImageHeader);
        const int rows = int(r.scalar(Op::NoticeClipboardImageRows));
        for (int y = 0; y < rows; ++y) r.action(Op::NoticeClipboardCopyRow, {double(y)});
        r.action(Op::NoticeClipboardUnlockMemory);
        if (!r.flag(Op::NoticeClipboardOpen)) {
            r.action(Op::NoticeClipboardFreeMemory);
            r.action(Op::NoticeClipboardDestroyOwner);
            failOp(r, Op::NoticeClipboardFailure, 4.);
        }
        if (r.flag(Op::NoticeClipboardOldText) && r.flag(Op::NoticeClipboardLockOld)) {
            r.action(Op::NoticeClipboardSaveOld);
            r.action(Op::NoticeClipboardUnlockOld);
        }
        r.action(Op::NoticeClipboardEmpty);
        const bool set = r.flag(Op::NoticeClipboardSetImage);
        r.action(Op::NoticeClipboardSaveSequence);
        r.action(Op::NoticeClipboardClose);
        if (!set) {
            r.action(Op::NoticeClipboardFreeMemory);
            r.action(Op::NoticeClipboardDestroyOwner);
            failOp(r, Op::NoticeClipboardFailure, 5.);
        }
        return true;
    }
    case WorkflowMethod::NoticeClipboardRestore:
        if (r.flag(Op::NoticeClipboardSequenceMatches) && r.flag(Op::NoticeClipboardOpen)) {
            r.action(Op::NoticeClipboardEmpty);
            if (!r.flag(Op::NoticeClipboardSavedEmpty) && r.flag(Op::NoticeClipboardAllocateSaved)) {
                if (r.flag(Op::NoticeClipboardLockSaved)) {
                    r.action(Op::NoticeClipboardCopySaved);
                    r.action(Op::NoticeClipboardUnlockMemory);
                    if (!r.flag(Op::NoticeClipboardSetText)) r.action(Op::NoticeClipboardFreeMemory);
                } else {
                    r.action(Op::NoticeClipboardFreeMemory);
                }
            }
            r.action(Op::NoticeClipboardClose);
        }
        r.action(Op::NoticeClipboardDestroyOwner);
        return true;

    // NoticeWindow
    case WorkflowMethod::NoticeWindowFindMessenger: {
        r.action(Op::NoticeWindowEnumerate);
        const int n = int(r.scalar(Op::NoticeWindowCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::NoticeWindowCandidate, {double(i)});
            if (!r.flag(Op::NoticeWindowVisible) || r.flag(Op::NoticeWindowHasParent)) continue;
            if (!r.flag(Op::NoticeWindowOpenProcess)) continue;
            const bool ok = r.flag(Op::NoticeWindowQueryPath);
            r.action(Op::NoticeWindowCloseProcess);
            if (!ok) continue;
            r.action(Op::NoticeWindowProcessName);
            if (!(a[0] != 0. ? r.flag(Op::NoticeWindowWechatName) : r.flag(Op::NoticeWindowQqName))) {
                continue;
            }
            r.action(Op::NoticeWindowTitle);
            const bool exact =
                a[0] != 0. ? r.flag(Op::NoticeWindowWechatTitle) : r.flag(Op::NoticeWindowQqTitle);
            r.action(Op::NoticeWindowScore, {exact ? 1. : 0.});
            if (r.flag(Op::NoticeWindowBetterScore)) r.action(Op::NoticeWindowChooseBest);
        }
        if (!r.flag(Op::NoticeWindowHasBest)) failOp(r, Op::NoticeWindowFailure, 0.);
        return true;
    }
    case WorkflowMethod::NoticeWindowPopups: {
        r.action(Op::NoticeWindowEnumerate);
        const int n = int(r.scalar(Op::NoticeWindowCount));
        for (int i = 0; i < n; ++i) {
            r.action(Op::NoticeWindowCandidate, {double(i)});
            if (r.flag(Op::NoticeWindowCandidateIsRoot) || !r.flag(Op::NoticeWindowVisible)) continue;
            if (a[0] != 0.) {
                if (!r.flag(Op::NoticeWindowSameProcess) || !r.flag(Op::NoticeWindowContactClass)) {
                    continue;
                }
            } else if ((!r.flag(Op::NoticeWindowSameProcess) && !r.flag(Op::NoticeWindowOwnerIsRoot)) ||
                       r.flag(Op::NoticeWindowAreaTooLarge)) {
                continue;
            }
            if (r.flag(Op::NoticeWindowPositiveArea)) r.action(Op::NoticeWindowAppendPopup);
        }
        r.action(Op::NoticeWindowSortPopups, {a[0]});
        return true;
    }
    case WorkflowMethod::NoticeWindowPopupCompare:
        out = r.call(a[0] != 0. ? Op::NoticeWindowAreaGreater : Op::NoticeWindowAreaLess);
        return true;
    case WorkflowMethod::NoticeWindowRender:
        r.action(Op::NoticeWindowEnumerateChildren);
        if (!r.flag(Op::NoticeWindowHasRender)) r.action(Op::NoticeWindowUseRootRender);
        return true;
    case WorkflowMethod::NoticeWindowRenderChild:
        if (r.flag(Op::NoticeWindowChromeClass)) {
            r.action(Op::NoticeWindowUseChildRender);
            return true;
        }
        out[0] = 1.;
        return true;
    case WorkflowMethod::NoticeWindowCapture: {
        if (r.flag(Op::NoticeWindowIconic)) failOp(r, Op::NoticeWindowFailure, 1.);
        if (!r.flag(Op::NoticeWindowClientRect) || r.scalar(Op::NoticeWindowClientWidth) <= 0. ||
            r.scalar(Op::NoticeWindowClientHeight) <= 0.) {
            failOp(r, Op::NoticeWindowFailure, 2.);
        }
        if (!r.flag(Op::NoticeWindowResponsive, {1000.})) failOp(r, Op::NoticeWindowFailure, 3.);
        if (!r.flag(Op::NoticeWindowGetDc)) failOp(r, Op::NoticeWindowFailure, 4.);
        r.action(Op::NoticeWindowCompatibleDc);
        r.action(Op::NoticeWindowBitmapInfo);
        r.action(Op::NoticeWindowCreateBitmap);
        if (!r.flag(Op::NoticeWindowHasDc) || !r.flag(Op::NoticeWindowHasBitmap)) {
            if (r.flag(Op::NoticeWindowHasBitmap)) r.action(Op::NoticeWindowDeleteBitmap);
            if (r.flag(Op::NoticeWindowHasDc)) r.action(Op::NoticeWindowDeleteDc);
            r.action(Op::NoticeWindowReleaseDc);
            failOp(r, Op::NoticeWindowFailure, 5.);
        }
        r.action(Op::NoticeWindowSelectBitmap);
        const bool ok = r.flag(Op::NoticeWindowPrint, {3.});
        if (ok) r.action(Op::NoticeWindowConvertImage);
        r.action(Op::NoticeWindowRestoreBitmap);
        r.action(Op::NoticeWindowDeleteBitmap);
        r.action(Op::NoticeWindowDeleteDc);
        r.action(Op::NoticeWindowReleaseDc);
        if (!ok || r.flag(Op::NoticeWindowFrameEmpty)) failOp(r, Op::NoticeWindowFailure, 6.);
        return true;
    }
    default:
        return false;
    }
}

} // namespace okww::rust::cpp_wf
