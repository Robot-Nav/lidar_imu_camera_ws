# RS to Velodyne
一个 ROS 工具，用于将 Robosense 点云转换为 Velodyne 点云格式，可直接用于下游算法，例如 LOAM、LEGO-LOAM、LIO-SAM 等。

## 目前支持：


### 1. [robosense XYZIRT] 转换为 [velodyne XYZIRT / XYZIR / XYZI]：（推荐）
支持 RS-16、RS-32、RS-Ruby、RS-BP 和 RS-Helios 激光雷达点云。

### 2. [robosense XYZI] 转换为 [velodyne XYZIR]：
支持 RS-16 和 RS-Ruby 激光雷达点云，更多型号支持即将推出。

### 注意：对于 rslidar_sdk v1.5+(2022)，需要对代码做少量修改。请参见 https://github.com/HViktorTsoi/rs_to_velodyne/issues/11。该修复很快会合并到主分支中。

## 用法

### 1. XYZIRT 输入
对于来自 `/rslidar_points` 的 **XYZIRT** 格式点云（注意，需要使用最新的
[rslidar_sdk](https://github.com/RoboSense-LiDAR/rslidar_sdk) 驱动才能获取此类型的点云）：
```
rosrun rs_to_velodyne rs_to_velodyne XYZIRT XYZIRT
# 或
rosrun rs_to_velodyne rs_to_velodyne XYZIRT XYZIR
# 或
rosrun rs_to_velodyne rs_to_velodyne XYZIRT XYZI
``` 
输出的点云为 Velodyne 格式的 **XYZIRT** / **XYZIR** / **XYZI** 点云，发布在 `/velodyne_points` 话题上。

### 2. XYZI 输入
对于来自 `/rslidar_points` 的 **XYZI** 格式点云：
```
rosrun rs_to_velodyne rs_to_velodyne XYZI XYZIR
``` 
输出的点云为 Velodyne 格式的 **XYZIR** 点云，发布在 `/velodyne_points` 话题上。


## 订阅话题
`/rslidar_points`：sensor_msgs.PointCloud2，来自 Robosense 激光雷达。

## 发布话题
`/velodyne_points`：sensor_msgs.PointCloud2，frame_id 为 `velodyne`。
