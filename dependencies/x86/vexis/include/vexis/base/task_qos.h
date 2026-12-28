#ifndef VEXIS_BASE_TASK_QOS_H_
#define VEXIS_BASE_TASK_QOS_H_

namespace Vexis {

enum class TaskQoS {
  kNone = -1,     // 不进入线程池: 在当前回调线程同步执行
  kRealTime = 0, // 走实时组: 绑核 + SCHED_FIFO (极低延迟)
  kNormal        // 走普通组: CFS 公平调度 (适合普通计算和IO)
};

}  // namespace Vexis

#endif  // VEXIS_BASE_TASK_QOS_H_
