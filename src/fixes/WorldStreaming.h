#pragma once

namespace fusionfixes::streaming {
void Install(bool directional, bool predictive, bool geometry);
void InstallResourceWake();
void InstallResourceBatch();
void InstallShapeBatch();
void InstallReferenceProcessing(bool deferRetries, bool adaptiveBudget);
void ReleaseTask(void* task);
void Reset();
}
