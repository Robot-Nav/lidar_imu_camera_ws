#### 1. 前置条件
(1) 准备一台 Ubuntu 电脑。建议使用 Ubuntu 14.04 或 Ubuntu 16.04。请勿使用虚拟机。
(2) 安装 ROS 完整桌面版（full-desktop）。我们测试过 Indigo 和 Kinetic。

####  2. 安装
(1). 将整个 rslidar 目录拷贝到 ROS 工作空间中，即 "~/catkin_ws/src"。

(2). 检查文件属性：

```
cd ~/catkin_ws/src/ros_rslidar/rslidar_drvier
chmod 777 cfg/*
cd ~/catkin_ws/src/ros_rslidar/rslidar_pointcloud
chmod 777 cfg/*
```

(3). 然后编译源码并安装：

```
cd ~/catkin_ws
catkin_make
```
#### 3. 配置 PC IP
默认情况下，RSLIDAR 的设备 IP 配置为 **192.168.1.200**，与之通信的 PC IP 为 **192.168.1.102**。默认端口 6677 为 RSLIDAR 的通信端口号，6699 为 PC 上的数据端口。
因此你需要将 PC 的 IP 配置为静态 IP **192.168.1.102**。

#### 4. 运行并查看实时数据
我们在 rslidar_pointcloud/launch 目录下提供了一个示例 launch 文件，可以运行该 launch 文件来查看点云数据。
(1). 打开一个新终端并运行：

```
cd ~/catkin_ws
source devel/setup.bash
roslaunch rslidar_pointcloud one.launch
```

(2). 打开另一个新终端并运行：

```
rviz
```
将 Fixed Frame 设置为 "**rslidar**"。
添加一个 PointCloud2 类型，并将话题设置为 "**rslidar_points**"。

#### 5. 关于激光雷达数据
在 "**rslidar_pointcloud/data**" 目录下，你可以找到对应传感器的激光雷达数据文件。默认情况下 launch 文件 "one.launch" 会加载以下三个文件：
- rslidar_pointcloud/data/angle.csv
- rslidar_pointcloud/data/ChannelNum.csv
- rslidar_pointcloud/data/curves.csv

如果你有多个 RSLIDAR，可以在 "**rslidar_pointcloud/data**" 下创建新的子目录，并将数据文件放入其中。然后你需要修改 launch 文件来启动你的激光雷达。我们提供了一个示例 launch 文件 "two_lidar.launch" 用于同时加载两个激光雷达，供参考。
