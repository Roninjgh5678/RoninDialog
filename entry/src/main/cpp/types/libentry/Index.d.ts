export const add: (a: number, b: number) => number;

// httpGetString返回Promise<string>(成功时为响应体,失败时为错误信息)
export const httpGetString: (url: string) => Promise<string>;

// 下载状态枚举
export enum DownloadState {
  IDLE = 0,        // 空闲
  RUNNING = 1,     // 运行中
  PAUSED = 2,      // 已暂停
  CANCELLED = 3    // 已取消
}

// 进度信息接口
export interface ProgressInfo {
  downloaded: number;  // 已下载字节数
  total: number;       // 总字节数
  percent: number;     // 下载百分比(0-100)
}

// 下载状态信息接口
export interface DownloadStatusInfo {
  exists: boolean;           // 下载是否存在
  state?: DownloadState;     // 下载状态
  downloaded?: number;       // 已下载字节数
  total?: number;           // 总字节数
}

/**
 * 下载文件(支持断点续传)
 * @param downloadId - 下载任务的唯一标识符
 * @param url - 下载URL
 * @param filePath - 保存文件路径
 * @param progressCallback - 可选的进度回调函数
 * @returns Promise<string> - 下载结果消息
 */
export const downloadFile: (
  downloadId: string,
  url: string,
  filePath: string,
  progressCallback?: (progress: ProgressInfo) => void
) => Promise<string>;

/**
 * 暂停下载
 * @param downloadId - 下载任务ID
 * @returns boolean - 是否成功暂停
 */
export const pauseDownload: (downloadId: string) => boolean;

/**
 * 继续/恢复下载
 * @param downloadId - 下载任务ID
 * @returns boolean - 是否成功继续
 */
export const resumeDownload: (downloadId: string) => boolean;

/**
 * 取消下载
 * @param downloadId - 下载任务ID
 * @returns boolean - 是否成功取消
 */
export const cancelDownload: (downloadId: string) => boolean;

/**
 * 清除下载记录(仅能清除非运行状态的下载)
 * @param downloadId - 下载任务ID
 * @returns boolean - 是否成功清除
 */
export const clearDownload: (downloadId: string) => boolean;

/**
 * 获取下载状态
 * @param downloadId - 下载任务ID
 * @returns DownloadStatusInfo - 下载状态信息
 */
export const getDownloadStatus: (downloadId: string) => DownloadStatusInfo;