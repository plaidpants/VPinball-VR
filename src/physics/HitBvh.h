// license:GPLv3+

#pragma once

#include "physics/collide.h"
#include "physics/hitable.h"

#include "ThreadPool.h"
#include "unordered_dense.h"

#ifdef ENABLE_SSE_OPTIMIZATIONS

// Finds the objects near a ball, for the static objects of the table. The quadtree only divides the table seen from above, and keeps the objects which
// are across a division in a list for which each box must be tested: with tables made of detailed meshes, a single search could test tens of thousands
// of boxes. This tree uses the 3 dimensions and each object is in a single small box, so the time only depends on what is really near the ball.
class HitBvh final
{
public:
   void Clear()
   {
      m_nodes.clear();
      m_groups.clear();
   }

   // Objects are identified by their position in the list, which must not change afterward
   void Build(const vector<HitObject*>& objects)
   {
      Clear();
      if (objects.empty())
         return;

      // The parts which may become not collidable have their own tree, to skip them at once
      vector<Item> items;
      items.reserve(objects.size());
      ankerl::unordered_dense::map<const IHitable*, vector<Item>> parts;
      for (size_t i = 0; i < objects.size(); i++)
      {
         const IHitable* const part = objects[i]->m_editable->GetIHitable();
         const Item item { objects[i]->m_hitBBox, ~static_cast<int>(i) };
         if (part != nullptr && !part->IsConstCollidable())
            parts[part].push_back(item);
         else
            items.push_back(item);
      }
      size_t nodeCount = 0;
      vector<std::pair<vector<Item>*, size_t>> roots;
      for (auto& [part, partItems] : parts)
      {
         if (partItems.size() <= 16)
         {
            items.insert(items.end(), partItems.begin(), partItems.end());
            continue;
         }
         items.push_back({ GetBounds(partItems.data(), partItems.size()), FIRST_GROUP + static_cast<int>(m_groups.size()) });
         m_groups.push_back({ part, static_cast<int>(nodeCount) });
         roots.emplace_back(&partItems, nodeCount);
         nodeCount += CountNodes(partItems.size());
      }
      m_root = static_cast<int>(nodeCount);
      roots.emplace_back(&items, nodeCount);
      nodeCount += CountNodes(items.size());
      m_nodes.resize(nodeCount);

      std::unique_ptr<ThreadPool> pool;
      if (objects.size() > 2 * ITEMS_PER_TASK)
         pool = std::make_unique<ThreadPool>(4);
      for (const auto& [rootItems, index] : roots)
         BuildNode(index, rootItems->data(), rootItems->size(), pool.get());
      if (pool)
      {
         pool->wait_until_empty();
         pool->wait_until_nothing_in_flight();
      }
   }

   // Calls visit(position in the list) for each object with a box touched by the sphere
   template <class Visitor> void Search(const Vertex3Ds& center, const float squaredRadius, const bool reverse, Visitor&& visit) const
   {
      if (m_nodes.empty())
         return;
      const __m128 x = _mm_set1_ps(center.x);
      const __m128 y = _mm_set1_ps(center.y);
      const __m128 z = _mm_set1_ps(center.z);
      const __m128 r = _mm_set1_ps(squaredRadius);
      const __m128 zero = _mm_setzero_ps();
      const int flip = reverse ? 3 : 0;
      int stack[128]; // Each level leaves at most 3 nodes here, and there are at most 16 levels in each of the 2 trees
      int size = 0;
      stack[size++] = m_root;
      while (size > 0)
      {
         int index = stack[--size];
         if (index >= FIRST_GROUP)
         {
            const Group& group = m_groups[index - FIRST_GROUP];
            if (!group.part->IsCollidable())
               continue;
            index = group.root;
         }
         const Node& node = m_nodes[index];
         const __m128 dx = _mm_max_ps(_mm_max_ps(_mm_sub_ps(_mm_load_ps(node.left), x), _mm_sub_ps(x, _mm_load_ps(node.right))), zero);
         const __m128 dy = _mm_max_ps(_mm_max_ps(_mm_sub_ps(_mm_load_ps(node.top), y), _mm_sub_ps(y, _mm_load_ps(node.bottom))), zero);
         const __m128 dz = _mm_max_ps(_mm_max_ps(_mm_sub_ps(_mm_load_ps(node.zlow), z), _mm_sub_ps(z, _mm_load_ps(node.zhigh))), zero);
         const __m128 d = _mm_add_ps(_mm_add_ps(_mm_mul_ps(dx, dx), _mm_mul_ps(dy, dy)), _mm_mul_ps(dz, dz));
         const int mask = _mm_movemask_ps(_mm_cmple_ps(d, r));
         if (mask == 0)
            continue;
         for (int i = 0; i < 4; i++)
         {
            const int child = i ^ flip;
            if ((mask & (1 << child)) == 0)
               continue;
            if (const int ref = node.child[child]; ref < 0)
               visit(static_cast<size_t>(~ref));
            else
               stack[size++] = ref;
         }
      }
   }

private:
   static constexpr int FIRST_GROUP = 0x40000000;
   static constexpr size_t ITEMS_PER_TASK = 16384;

   struct Item
   {
      FRect3D box;
      int ref; // Below 0: object, from FIRST_GROUP: part, otherwise node
   };

   struct alignas(16) Node
   {
      float left[4], right[4], top[4], bottom[4], zlow[4], zhigh[4]; // Boxes of the children. Without child the distance is infinite
      int child[4];
   };

   struct Group
   {
      const IHitable* part;
      int root;
   };

   // Each child has as many items as a complete tree, except the last one
   static size_t GetChildSize(const size_t count)
   {
      size_t size = 1;
      while (size * 4 < count)
         size *= 4;
      return size;
   }

   static size_t CountNodes(const size_t count) // For at least one item
   {
      const size_t childSize = GetChildSize(count);
      if (childSize == 1)
         return 1;
      const size_t complete = (childSize - 1) / 3; // Nodes of a complete child
      const size_t last = count % childSize;
      return 1 + (count / childSize) * complete + (last > 1 ? CountNodes(last) : 0);
   }

   static FRect3D GetBounds(const Item* const items, const size_t count)
   {
      FRect3D bounds = items[0].box;
      for (size_t i = 1; i < count; i++)
      {
         const FRect3D& box = items[i].box;
         bounds.left = min(bounds.left, box.left);
         bounds.right = max(bounds.right, box.right);
         bounds.top = min(bounds.top, box.top);
         bounds.bottom = max(bounds.bottom, box.bottom);
         bounds.zlow = min(bounds.zlow, box.zlow);
         bounds.zhigh = max(bounds.zhigh, box.zhigh);
      }
      return bounds;
   }

   static float GetCenter(const FRect3D& box, const int axis) // Times 2
   {
      const float center = axis == 0 ? box.left + box.right : axis == 1 ? box.top + box.bottom : box.zlow + box.zhigh;
      return infNaN(center) ? 0.f : center;
   }

   // Puts the items which are first along the longest axis before the position
   static void Split(Item* const items, const size_t count, const size_t position)
   {
      if (position >= count)
         return;
      int axis = 0;
      float longest = -1.f;
      for (int i = 0; i < 3; i++)
      {
         float low = FLT_MAX, high = -FLT_MAX;
         for (size_t j = 0; j < count; j++)
         {
            const float center = GetCenter(items[j].box, i);
            low = min(low, center);
            high = max(high, center);
         }
         if (high - low > longest)
         {
            longest = high - low;
            axis = i;
         }
      }
      std::nth_element(items, items + position, items + count, [axis](const Item& a, const Item& b) { return GetCenter(a.box, axis) < GetCenter(b.box, axis); });
   }

   void BuildNode(const size_t index, Item* const items, const size_t count, ThreadPool* const pool)
   {
      const size_t childSize = GetChildSize(count);
      Split(items, count, childSize * 2);
      Split(items, min(count, childSize * 2), childSize);
      if (count > childSize * 2)
         Split(items + childSize * 2, count - childSize * 2, childSize);

      Node& node = m_nodes[index];
      size_t next = index + 1;
      for (size_t i = 0; i < 4; i++)
      {
         const size_t start = i * childSize;
         if (start >= count)
         {
            node.left[i] = node.top[i] = node.zlow[i] = FLT_MAX;
            node.right[i] = node.bottom[i] = node.zhigh[i] = -FLT_MAX;
            node.child[i] = 0;
            continue;
         }
         Item* const childItems = items + start;
         const size_t childCount = min(childSize, count - start);
         const FRect3D box = GetBounds(childItems, childCount);
         node.left[i] = box.left;
         node.right[i] = box.right;
         node.top[i] = box.top;
         node.bottom[i] = box.bottom;
         node.zlow[i] = box.zlow;
         node.zhigh[i] = box.zhigh;
         if (childCount == 1)
         {
            node.child[i] = childItems[0].ref;
            continue;
         }
         node.child[i] = static_cast<int>(next);
         if (pool != nullptr && childCount > ITEMS_PER_TASK)
            pool->enqueue([this, next, childItems, childCount, pool]() { BuildNode(next, childItems, childCount, pool); });
         else
            BuildNode(next, childItems, childCount, nullptr);
         next += CountNodes(childCount);
      }
   }

   vector<Node> m_nodes;
   vector<Group> m_groups;
   int m_root = 0;
};

#endif
