"""머티리얼 그래프를 코드로 다시 만들 때 함께 쓰는 도우미."""
import unreal

MEL = unreal.MaterialEditingLibrary
_MAX_PASSES = 16


def clear(mat):
    """머티리얼 식을 모두 지우고 남은 수를 돌려준다(보통 0).
    delete_all_material_expressions는 한 번에 일부만 지우므로(5.8에서 86 → 43개 남음 확인) 0이 될 때까지 반복한다. 남으면 옛 노드와 새 노드가 섞인다."""
    for _ in range(_MAX_PASSES):
        if MEL.get_num_material_expressions(mat) == 0:
            break
        MEL.delete_all_material_expressions(mat)
    return MEL.get_num_material_expressions(mat)
