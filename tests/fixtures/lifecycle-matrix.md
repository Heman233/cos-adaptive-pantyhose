# LIFE-01 lifecycle test contract

The lifecycle contract uses equipment events and final snapshots only. Fixed
sleeps, frame polling and guessed delays are not valid substitutes.

## Required ordering and lifecycle scenarios

| ID | Operation | Expected result |
|---|---|---|
| LIFE-S01 | 先穿袜，再穿鞋 | Final channels match the reference baseline |
| LIFE-S02 | 先穿鞋，再穿袜 | Final result matches S01 |
| LIFE-S03 | 同帧穿袜和鞋 | Final result matches S01/S02 without stale baseline |
| LIFE-S04 | 同帧穿袜、鞋和共享 morph 网格 | Shared mesh is not cleared; no floating mesh or crash |
| LIFE-S05 | 换鞋 | Old shoe channels reset; new shoe resolves correctly |
| LIFE-S06 | 换袜 | New profile applies without stale-profile override |
| LIFE-S07 | 只脱鞋 | Returns to barefoot/flat state |
| LIFE-S08 | 只脱袜 | Stops stocking writes and clears old channels |
| LIFE-S09 | 读档 | Re-evaluates and matches equipped state |
| LIFE-S10 | 新游戏 | Re-evaluates without empty-player/equipment errors |
| LIFE-S11 | 重启并读档 | Ledger and final state survive process restart |
| LIFE-S12 | 安全卸载 | Ledger clears all previously written channels |

## Additional channel/profile scenarios

- `Heel` without `NoHeel`
- Forward and reverse `HighHeel`/`Heel` mappings
- UBE multi-channel updates and rollback
- Shared body/shoe channel collision blocking
- Unverified or hash-mismatched profiles
- Bodystocking slot handling
